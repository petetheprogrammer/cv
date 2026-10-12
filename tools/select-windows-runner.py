"""Choose a runner without weakening verification or routing forks to PROX."""
import json
import os
from pathlib import Path

HOSTED = 'windows-2022'
LOCAL = 'apollo-prox-windows'


def select(event, kind, actor, triggering_actor, repository, default='', request=''):
    choice = request if request not in ('', 'default') else (default or 'github')
    if choice not in ('github', 'prox'):
        raise ValueError('Windows runner must be github or prox.')
    repo = event.get('repository', {})
    owner = repo.get('owner', {}).get('login')
    trusted = (repo.get('private') is True and repo.get('full_name') == repository
               and repository == 'petetheprogrammer/cv'
               and owner == actor == triggering_actor == 'petetheprogrammer')
    if kind == 'pull_request':
        pr = event.get('pull_request', {})
        trusted = trusted and (pr.get('head', {}).get('repo', {}).get('full_name') == repository
                               and pr.get('user', {}).get('login') == owner)
    elif kind == 'push':
        trusted = trusted and event.get('ref') == 'refs/heads/main'
    elif kind != 'workflow_dispatch':
        trusted = False
    return LOCAL if choice == 'prox' and trusted else HOSTED


def main():
    runner = select(json.loads(Path(os.environ['GITHUB_EVENT_PATH']).read_text(encoding='utf-8')),
                    os.environ['GITHUB_EVENT_NAME'], os.environ['GITHUB_ACTOR'],
                    os.environ['GITHUB_TRIGGERING_ACTOR'], os.environ['GITHUB_REPOSITORY'],
                    os.environ.get('APOLLO_WINDOWS_RUNNER', ''), os.environ.get('APOLLO_RUNNER_REQUEST', ''))
    with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf-8') as stream:
        stream.write('runner=' + runner + '\n')
    message = ('Windows verification: PROX dedicated Windows account, up to 8 compilation jobs.'
               if runner == LOCAL else 'Windows verification: GitHub-hosted Windows, 2 compilation jobs.')
    print(message)
    with open(os.environ['GITHUB_STEP_SUMMARY'], 'a', encoding='utf-8') as stream:
        stream.write(message + '\n')


if __name__ == '__main__':
    main()
