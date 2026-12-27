"""buttons.py : writes the settings "pad_..." of recomplauncher.json from runtime/buttons.h (run it after changing that list)."""
import re, json
h = open('runtime/buttons.h').read(); q = r'"([^"]*)"'
B = re.findall(r'X\(%s, %s, [^,]*, (?:"[^"]*"|0), %s, %s, %s\)' % (q, q, q, q, q), h)
A = re.findall(r'X\(%s, %s\)' % (q, q), h); assert len(B) == 20 and len(A) == 29
def row(name, first, xbox, ps, nin):
    label = xbox if xbox == ps == nin else xbox if xbox == nin and len(ps) < 3 else f'{xbox} / {ps}'
    r = dict(id='pad_' + name, label=label, **({'help': f'On a Switch controller: {nin}.'} if xbox != nin else {}), group='Controller buttons', **{'in': 'pad'})
    i = json.dumps(r, ensure_ascii=False)[:-1]
    c = ',\n'.join('        { "label": %s, "set": { "%s": "%s" } }' % (json.dumps(l), name, v) for v, l in A)
    return '    %s,\n      "choices": [\n%s\n      ],\n      "defaults": { "%s": "%s" }\n    }' % (i, c, name, first)
t = open('recomplauncher.json').read()
t = re.sub(r'(,\n    \{"id": "pad_[^\n]*\n      "choices": \[\n(?:        [^\n]*\n)*      \],\n[^\n]*\n    \})+', '', t)
end = '\n  ],\n  "saves"'; assert t.count(end) == 1
t = t.replace(end, ',\n' + ',\n'.join(row(*b) for b in B) + end); json.loads(t); open('recomplauncher.json', 'w').write(t)
