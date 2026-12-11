import glob, re, collections, os
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
files = sorted(glob.glob('content/**/*.scn', recursive=True))
words = ['忽然', '突然', '终于', '不禁', '微微', '轻轻', '缓缓', '静静', '默默', '悄悄', '深深', '紧紧', '慢慢', '渐渐',
         '一种', '一样', '似的', '如同', '好似', '宛如', '般', '格外', '异常', '无比', '十分', '非常', '其实', '原来',
         '后来', '从此', '命运', '宿命', '注定', '灵魂', '内心', '心底', '心头', '眼眶', '嘴角', '眉头', '呼吸', '心跳',
         '颤抖', '沉默', '寂静', '安静', '凝重', '沉重', '压抑', '窒息', '凝固', '——', '……', '仿佛', '像是', '似乎',
         '那种', '这种', '空气', '那一刻', '说不清', '目光', '眼神', '凝视', '顿了顿', '忽然明白', '不是', '而是', '并非',
         '与其', '不如', '既不', '也不', '没有', '像是', '好像', '仿佛', '大概', '也许', '或许', '可能', '应该', '必须',
         '你知道', '你想起', '你发现', '你看着', '你听见', '你想起', '这一刻', '此刻', '此时', '那时', '当年', '多年以后',
         '后来你会', '很多年以后', '你后来']
tot = collections.Counter()
nchar = 0
for f in files:
    s = open(f, encoding='utf-8').read()
    # 只统计正文行（去掉 @ 指令行与注释）
    body = '\n'.join(l for l in s.split('\n') if not l.startswith('@') and not l.startswith('#'))
    nchar += len(body)
    for w in set(words):
        tot[w] += body.count(w)
print('正文字数', nchar)
for w, v in tot.most_common():
    if v:
        print('%5d  %s' % (v, w))
