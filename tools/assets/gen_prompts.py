#!/usr/bin/env python3
"""生图任务清单：把公有领域照片整理成"活档案"风格生图任务的输入包。

背景：当前肖像/背景用的是公有领域历史照片（D8 决策：活档案美术 = 手绘上色的真实档案照片）。
以后若改用生图模型（img2img / ControlNet / 参考图模式），本脚本生成的清单可直接喂给模型：
  - 参考图：assets/portraits/<id>.jpg 或 assets/backgrounds/<id>.jpg（PD 照片，版权干净）
  - 提示词：统一风格后缀 + 每个资产的主体描述
  - 输出建议：assets/gen/portraits/<id>.png、assets/gen/backgrounds/<id>.png

用法：
  python tools/assets/gen_prompts.py            # 写 assets/_gen/prompts.json 与 assets/_gen/README.md
"""
import json, os, glob

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, 'assets', '_gen')

STYLE = ('hand-tinted archival photograph, silver gelatin print with muted oil tints, '
         '1940s British documentary photography, soft key light, deep shadows, fine film grain, '
         'restored print, realistic, no text, no watermark, no logo')
NEG = ('cartoon, anime, illustration, 3d render, cgi, modern clothing, smartphone, neon, '
       'text, caption, watermark, signature, logo, deformed face, extra fingers, extra limbs, '
       'oversaturated, hdr, plastic skin')
PORTRAIT = ('bust portrait of {name}, {role}, {era}, facing camera, calm neutral expression, '
            'dark plain background, 85mm lens, shallow depth of field')
PLACE = ('empty interior or exterior view of {zh} ({en}), London, {year}, no people in foreground, '
         'wide angle, eye level, period furniture and fittings')
# 序章与正篇的时间不同：同一个人要出两张脸
AGE_OVERRIDE = {
    'churchill': {
        'prologue': ('bust portrait of Winston Churchill in 1921, aged 47, dark hair, lean face, '
                     'three-piece suit, facing camera, calm neutral expression, dark plain background'),
    },
}


def year_of(born: str, year: int) -> str:
    try:
        b = int(born[:4])
    except Exception:
        return '1940s'
    age = year - b
    return 'aged %d, in %d' % (age, year)


def english_names(people):
    """人名的英文写法：查中文维基的跨语言链接，结果缓存到 tools/assets/people_en.json。"""
    cache_path = os.path.join(ROOT, 'tools', 'assets', 'people_en.json')
    cache = json.load(open(cache_path, encoding='utf-8')) if os.path.exists(cache_path) else {}
    todo = [p for p in people if p['id'] not in cache]
    if todo:
        try:
            import requests, time
            ua = {'User-Agent': 'DarkestHourGameAssetFetcher/0.1 (educational game project; contact: local)'}
            for p in todo:
                try:
                    r = requests.get('https://zh.wikipedia.org/w/api.php', params={
                        'action': 'query', 'format': 'json', 'prop': 'langlinks', 'lllang': 'en',
                        'redirects': 1, 'titles': p['name']}, headers=ua, timeout=20)
                    pages = r.json().get('query', {}).get('pages', {})
                    en = ''
                    for _, pg in pages.items():
                        for ll in pg.get('langlinks', []):
                            en = ll.get('*', '')
                    cache[p['id']] = en
                except Exception:
                    cache[p['id']] = ''
                time.sleep(1.0)
            json.dump(cache, open(cache_path, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
        except ImportError:
            pass
    return cache


def main() -> None:
    os.makedirs(OUT, exist_ok=True)
    people = json.load(open(os.path.join(ROOT, 'content', 'data', 'people.json'), encoding='utf-8'))['people']
    en_names = english_names(people)
    places = json.load(open(os.path.join(ROOT, 'content', 'data', 'places.json'), encoding='utf-8'))['places']
    items = []
    for p in people:
        pid = p.get('portrait') or p['id']
        ref = os.path.join('assets', 'portraits', pid + '.jpg')
        body = PORTRAIT.format(name=en_names.get(p['id']) or p['name'], role=p.get('role', ''), era=year_of(p.get('born', ''), 1940))
        e = {'id': pid, 'kind': 'portrait', 'name': p['name'], 'en': en_names.get(p['id'], ''), 'role': p.get('role', ''),
             'reference': ref if os.path.exists(os.path.join(ROOT, ref)) else None,
             'prompt': body + ', ' + STYLE, 'negative': NEG,
             'output': 'assets/gen/portraits/%s.png' % pid,
             'size': '832x1216', 'strength': 0.45, 'note': '参考图缺失时改用纯文生图，strength 提到 0.75'}
        if pid in AGE_OVERRIDE:
            for k, v in AGE_OVERRIDE[pid].items():
                e.setdefault('variants', {})[k] = {'prompt': v + ', ' + STYLE, 'negative': NEG,
                                                   'output': 'assets/gen/portraits/%s_%s.png' % (pid, k),
                                                   'note': '无合适参考图，建议纯文生图或用 1940 年照片做参考、提示词写明年龄'}
        items.append(e)
    seen = set()
    for q in places:
        bid = q.get('background') or q['id']
        if bid in seen:
            continue
        seen.add(bid)
        ref = os.path.join('assets', 'backgrounds', bid + '.jpg')
        body = PLACE.format(zh=q['zh'], en=q['en'], year='1940')
        items.append({'id': bid, 'kind': 'background', 'name': q['zh'], 'en': q['en'],
                      'reference': ref if os.path.exists(os.path.join(ROOT, ref)) else None,
                      'prompt': body + ', ' + STYLE, 'negative': NEG + ', people, crowd, cars after 1945',
                      'output': 'assets/gen/backgrounds/%s.png' % bid,
                      'size': '1344x768', 'strength': 0.5,
                      'note': '16:9 横图；UI 会在底部压一层渐变，正文区在画面下方 40%，主体不要放在底部'})
    json.dump({'style': STYLE, 'negative': NEG, 'items': items}, open(os.path.join(OUT, 'prompts.json'), 'w', encoding='utf-8'),
              ensure_ascii=False, indent=1)
    n_p = sum(1 for i in items if i['kind'] == 'portrait')
    n_b = sum(1 for i in items if i['kind'] == 'background')
    n_ref = sum(1 for i in items if i['reference'])
    md = ['# 生图任务清单', '',
          '由 `tools/assets/gen_prompts.py` 生成。共 %d 项：肖像 %d，背景 %d；已有参考图 %d。' % (len(items), n_p, n_b, n_ref), '',
          '## 用法', '',
          '1. 每个条目有 `reference`（公有领域照片，版权干净）和 `prompt`（主体 + 统一风格后缀）。',
          '2. 用 img2img / ControlNet / 参考图模式，参考强度 `strength`；参考图缺失的条目改纯文生图。',
          '3. 输出到 `output` 指定路径，尺寸 `size`。',
          '4. 生成后人工挑选：脸部要像本人、年代要对、没有多余手指、没有文字水印。',
          '5. 选定的图登记到 `assets/ASSETS_LICENSES.md`：生图模型、模型版本、提示词、参考图来源。', '',
          '## 统一风格', '', '> ' + STYLE, '', '## 统一负面词', '', '> ' + NEG, '',
          '## 清单', '', '| id | 类型 | 名称 | 参考图 | 输出 |', '|---|---|---|---|---|']
    for i in items:
        md.append('| %s | %s | %s | %s | %s |' % (i['id'], i['kind'], i['name'], i['reference'] or '（无）', i['output']))
    open(os.path.join(OUT, 'README.md'), 'w', encoding='utf-8').write('\n'.join(md) + '\n')
    print('items', len(items), 'portraits', n_p, 'backgrounds', n_b, 'with reference', n_ref)


if __name__ == '__main__':
    main()
