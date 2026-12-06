#!/usr/bin/env python3
"""Print a KiCad netlist (kicadsexpr format) as one line per net.

Usage: netlist.py FILE.net

Output:
  - parts: reference and value, one per line
  - nets: "NAME: REF.PIN(function) ..." for every net with a wire
  - pins left open without a no-connect flag (likely forgotten wires)

Pins marked with a no-connect flag are left out: they are open on purpose.
"""

import re
import sys


def tokenize(text):
    return re.findall(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+', text)


def parse(tokens):
    """Turn tokens into nested lists; strings lose their quotes."""
    stack = [[]]
    for tok in tokens:
        if tok == '(':
            stack.append([])
        elif tok == ')':
            done = stack.pop()
            stack[-1].append(done)
        elif tok.startswith('"'):
            stack[-1].append(tok[1:-1])
        else:
            stack[-1].append(tok)
    return stack[0][0]


def children(node, key):
    return [c for c in node[1:] if isinstance(c, list) and c and c[0] == key]


def field(node, key):
    found = children(node, key)
    return found[0][1] if found and len(found[0]) > 1 else ''


def pin_name(node):
    """'GPIO8_12' -> 'GPIO8'; generic connector names ('Pin_5_5') -> ''."""
    pin = field(node, 'pin')
    function = field(node, 'pinfunction')
    function = re.sub(r'_' + re.escape(pin) + r'$', '', function)
    if re.fullmatch(r'Pin_\d+|~', function) or function == pin:
        return ''
    return function


def pin_label(node):
    ref, pin = field(node, 'ref'), field(node, 'pin')
    name = pin_name(node)
    return f'{ref}.{pin}({name})' if name else f'{ref}.{pin}'


def sort_key(text):
    return [int(s) if s.isdigit() else s for s in re.split(r'(\d+)', text)]


def main():
    if len(sys.argv) != 2:
        sys.exit('usage: netlist.py FILE.net')
    with open(sys.argv[1], encoding='utf-8') as f:
        root = parse(tokenize(f.read()))

    print('# Parts')
    parts = children(children(root, 'components')[0], 'comp')
    for comp in sorted(parts, key=lambda c: sort_key(field(c, 'ref'))):
        print(f"{field(comp, 'ref')}: {field(comp, 'value')}")

    print('\n# Nets')
    open_pins = []
    for net in children(children(root, 'nets')[0], 'net'):
        name = field(net, 'name')
        nodes = children(net, 'node')
        wired = [n for n in nodes if 'no_connect' not in field(n, 'pintype')]
        if name.startswith('unconnected-') or len(nodes) == 1:
            open_pins += [pin_label(n) for n in wired]
            continue
        labels = sorted((pin_label(n) for n in nodes), key=sort_key)
        print(f"{name.lstrip('/')}: {' '.join(labels)}")

    print('\n# Open pins without a no-connect flag')
    print(' '.join(sorted(open_pins, key=sort_key)) or '(none)')


if __name__ == '__main__':
    main()
