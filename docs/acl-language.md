# Apollo Control Language: staged design

ACL is an original PC-executed controller language. No GPC source, compiler, runtime, bytecode, formats or documentation is used. The user's sample is a provisional requirements sketch, not a frozen grammar.

Current work implements C++ controller values and bounded transformations only. `ControllerState`, `ProcessingGraph` and deterministic trace tests establish the first scripting API experiments. There is no ACL parser, compiler or VM in this milestone.

Before grammar work, specify and test input/output snapshots, edge events, handler ordering, disconnect behavior, timers, hold durations, tick-time semantics, settings and non-blocking sequences through a direct C++ API. Tests must establish identical replay behavior and fault recovery without a parser.

Then write the original grammar/type rules and implement source locations, lexer, AST/parser, semantic analysis and diagnostics. Design a versioned bytecode with validated instructions/operands, fixed memory and per-frame budgets; add a deterministic VM and corrupted-bytecode tests. Editor/debugging integration follows runtime stability. Scripts have no ambient device, filesystem, network or subprocess access; sensitive actions go through separately authorized host capabilities.

File extension, syntax, handler order, timer units, numeric representation and bytecode layout are deliberately undecided. Phase 2 controller proofs precede Phase 6 compiler work.
