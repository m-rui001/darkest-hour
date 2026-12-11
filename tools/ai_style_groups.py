import glob, re, collections, os, json
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
files = sorted(glob.glob('content/**/*.scn', recursive=True))
report = open('tools/_ai_style_report.txt', encoding='utf-8').read()
hits = collections.defaultdict(list)
cur = None
for l in report.split('\n'):
    if l.startswith('### '):
        cur = l[4:].strip().replace('/', os.sep)
    elif l.startswith('  [') and cur:
        hits[cur].append(l.strip())
sizes = {f: len(open(f, encoding='utf-8').read()) for f in files}
order = sorted(files, key=lambda f: -sizes[f])
groups = [[], [], [], []]
load = [0, 0, 0, 0]
for f in order:
    i = load.index(min(load))
    groups[i].append(f); load[i] += sizes[f]
out = {}
for gi, g in enumerate(groups):
    lines = []
    for f in g:
        lines.append('- %s（%d 字）' % (f.replace(os.sep, '/'), sizes[f]))
        for h in hits.get(f, []):
            lines.append('    ' + h)
    out['G%d' % (gi + 1)] = '\n'.join(lines)
    print('G%d' % (gi + 1), len(g), 'files', load[gi], 'chars', sum(len(hits.get(f, [])) for f in g), 'hits')
json.dump(out, open('tools/_ai_style_groups.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
