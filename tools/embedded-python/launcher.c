/* Apollo's Cython objects are linked into this process, never extracted.
 * Third-party CPython/ML libraries stay in the adjacent portable runtime. */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <windows.h>
#include <wchar.h>
#include "embedded_modules.h"

int wmain(int argc, wchar_t **argv) {
    wchar_t executable[32768];
    DWORD length = GetModuleFileNameW(NULL, executable, 32768);
    if (!length || length >= 32768) return 1;
    wchar_t runtime[32768], bundle[32768];
    wcscpy(runtime, executable);
    wchar_t *separator = wcsrchr(runtime, L'\\');
    if (!separator) return 1;
    *separator = 0;
    wcscpy(bundle, runtime);
    separator = wcsrchr(bundle, L'\\');
    if (!separator) return 1;
    *separator = 0;
    // Register compiled init functions before CPython initializes.
    if (apollo_register_modules() < 0) return 1;
    PyConfig config;
    PyConfig_InitIsolatedConfig(&config);
    config.buffered_stdio = 0;
    config.write_bytecode = 0;
    config.site_import = 0;
    config.parse_argv = 1;
    PyStatus status = PyConfig_SetString(&config, &config.program_name, executable);
    if (!PyStatus_Exception(status)) status = PyConfig_SetString(&config, &config.home, runtime);
    // An embedding host with an explicit home does not inherit python.exe's
    // _pth discovery. Pin the same three portable paths ourselves.
    config.module_search_paths_set = 1;
    wchar_t search[32768];
    if (wcslen(runtime) > 32700) { PyConfig_Clear(&config); return 1; }
    const wchar_t *suffixes[] = {L"\\python312.zip", L"", L"\\Lib\\site-packages"};
    for (int i = 0; i < 3 && !PyStatus_Exception(status); ++i) {
        wcscpy(search, runtime); wcscat(search, suffixes[i]);
        status = PyWideStringList_Append(&config.module_search_paths, search);
    }
    // Preserve ordinary CPython CLI for offline test tooling. Application entry
    // points are allowlisted and do not interpolate command-line data as code.
    wchar_t **arguments = PyMem_RawMalloc((argc + 2) * sizeof(wchar_t *));
    if (!arguments) { PyConfig_Clear(&config); return 1; }
    int count = 0;
    for (int i = 0; i < argc; ++i) {
        if (i > 0 && wcscmp(argv[i], L"--apollo-module") == 0) {
            arguments[count++] = L"-c";
            arguments[count++] = L"import _apollo_embed; _apollo_embed.run_entry()";
            for (++i; i < argc; ++i) arguments[count++] = argv[i];
            break;
        }
        arguments[count++] = argv[i];
    }
    if (!PyStatus_Exception(status)) status = PyConfig_SetArgv(&config, count, arguments);
    if (!PyStatus_Exception(status)) status = Py_InitializeFromConfig(&config);
    PyMem_RawFree(arguments);
    PyConfig_Clear(&config);
    if (PyStatus_Exception(status)) Py_ExitStatusException(status);
    PyObject *root = PyUnicode_FromWideChar(bundle, -1);
    PyObject *modules = apollo_module_index();
    int failed = !root || !modules;
    if (!failed) failed = PySys_SetObject("_apollo_bundle", root) < 0 ||
                          PySys_SetObject("_apollo_embedded_modules", modules) < 0;
    Py_XDECREF(root); Py_XDECREF(modules);
    if (!failed) failed = PyRun_SimpleString("import _apollo_embed; _apollo_embed.install()") != 0;
    if (failed) { PyErr_Print(); Py_FinalizeEx(); return 1; }
    return Py_RunMain();
}
