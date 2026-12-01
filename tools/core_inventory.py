"""Count nonoverlapping physical core function spans and their complement."""
import argparse
import bisect
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def masked(source):
    pattern = r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|^[ \t]*\#.*(?:\\\n.*)*'
    return re.sub(pattern, lambda m: ''.join('\n' if c == '\n' else ' ' for c in m[0]),
                  source, flags=re.MULTILINE)


def inventory(source):
    code = masked(source)
    newlines = [-1] + [m.start() for m in re.finditer('\n', source)]
    line = lambda pos: bisect.bisect_left(newlines, pos)
    pairs = {}
    stack = []
    for pos, c in enumerate(code):
        if c == '{':
            stack.append(pos)
        elif c == '}':
            assert stack, ('unmatched close', line(pos))
            pairs[stack.pop()] = pos
    assert not stack, ('unmatched opens', stack)
    functions = []
    scopes = []

    def scope(begin, end, prefix=''):
        start = begin
        pos = begin
        parentheses = 0
        while pos < end:
            c = code[pos]
            if c == '(':
                parentheses += 1
            elif c == ')':
                parentheses -= 1
            elif c == ';' and not parentheses:
                start = pos + 1
            elif c == '{':
                finish = pairs[pos]
                if parentheses:
                    pos = finish + 1
                    continue
                decl = code[start:pos].strip()
                match = re.search(r'\bnamespace\s*([\w:]*)\s*$', decl)
                if match:
                    name = match[1] or '(anonymous)'
                    scopes.append({'name': prefix + name, 'start': line(start), 'end': line(finish)})
                    scope(pos + 1, finish, prefix + name + '::')
                elif re.match(r'(?:struct|class)\s+\w+', decl):
                    name = re.match(r'(?:struct|class)\s+(\w+)', decl)[1]
                    scope(pos + 1, finish, prefix + name + '::')
                elif '(' in decl and not re.match(r'(?:struct|class|enum)\b', decl):
                    # File/namespace functions only; nested lambdas/methods belong to their enclosing span.
                    candidates = list(re.finditer(r'([\w:~]+)\s*\(', decl))
                    candidates = [m for m in candidates if m[1] not in {'__declspec', 'alignas', 'decltype', 'sizeof'}]
                    if candidates and not re.search(r'=\s*[^;]*$', decl.split('(', 1)[0]):
                        name = candidates[0][1]
                        first = start + re.search(r'\S', code[start:pos]).start()
                        functions.append({'name': prefix + name, 'short': name.split('::')[-1],
                                          'start': line(first), 'end': line(finish),
                                          'lines': line(finish) - line(first) + 1})
                pos = finish
                start = finish + 1
            pos += 1

    scope(0, len(code))
    covered = set()
    for function in functions:
        span = set(range(function['start'], function['end'] + 1))
        assert not (covered & span), function
        covered |= span
    lines = source.splitlines()
    code_lines = code.splitlines()
    remainder = [i for i in range(1, len(lines) + 1) if i not in covered]
    nonfunction = {}
    for number in remainder:
        text = lines[number - 1].strip()
        kind = ('blank' if not text else 'include' if text.startswith('#include')
                else 'comment' if not code_lines[number - 1].strip() else 'declaration_or_scope')
        nonfunction[kind] = nonfunction.get(kind, 0) + 1
    result = {'physical': len(lines), 'nonblank': sum(bool(x.strip()) for x in lines),
              'function_count': len(functions), 'function_lines': len(covered),
              'nonfunction_lines': len(remainder), 'nonfunction': nonfunction,
              'functions': functions, 'scopes': scopes}
    assert result['function_lines'] + result['nonfunction_lines'] == result['physical']
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--revision', help='Read an immutable git revision instead of the working tree.')
    parser.add_argument('--json', action='store_true')
    args = parser.parse_args()
    source = (subprocess.check_output(['git', 'show', args.revision + ':Drivables.cpp'], cwd=ROOT, text=True)
              if args.revision else (ROOT / 'Drivables.cpp').read_text())
    result = inventory(source)
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        print(json.dumps({k: v for k, v in result.items() if k not in {'functions', 'scopes'}}, indent=2))
        for function in result['functions']:
            print(f"{function['start']:5}-{function['end']:5} {function['lines']:4} {function['name']}")


if __name__ == '__main__':
    main()
