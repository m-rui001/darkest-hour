#!/usr/bin/env python3
"""抓取人物肖像：Wikidata P18 优先，Commons 检索兜底；只收公有领域 / CC0；人脸检测裁成半身像。

比按关键词搜 Commons 可靠：P18 是人工维护的"这个人的代表图"；检索兜底要求标题里出现姓氏。
流程：英文名 → wbsearchentities → wbgetentities(P18) → Commons imageinfo（授权 + 960px 缩略图）
      → 授权不合格则 Commons 检索 → 下载 → cv2 人脸检测裁切（5:7）→ assets/portraits/<id>.jpg

用法：
  python tools/assets/fetch_wikidata.py                 # 只补缺失的
  python tools/assets/fetch_wikidata.py --redo a,b,c    # 强制重抓指定 id
  python tools/assets/fetch_wikidata.py --dry           # 只打印将要抓的
  python tools/assets/fetch_wikidata.py --sheet         # 生成联系表 assets/_contact/portrait_sheet.jpg
"""
import argparse, collections, json, os, re, time

import requests

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UA = {'User-Agent': 'DarkestHourGameAssetFetcher/0.1 (educational game project; contact: local)'}
OUT = os.path.join(ROOT, 'assets', 'portraits')
RAW = os.path.join(ROOT, 'assets', 'raw', 'portraits')
LIC = os.path.join(RAW, 'LICENSES.tsv')
CACHE = os.path.join(ROOT, 'tools', 'assets', 'people_en.json')
MANIFEST = os.path.join(ROOT, 'tools', 'assets', 'manifest_people.json')
S = requests.Session()
S.headers.update(UA)

PERSON_HINT = re.compile(r'(人物|政治|首相|大臣|部长|将军|元帅|海军|空军|陆军|科学家|记者|作家|演员|商人|工程师|医生|律师|外交|贵族|议员|总统|主席|总司令|画家|音乐|导演|军官|士兵|活动家|工会|编辑|出版|银行|工业|建筑师|飞行员|数学|物理|化学|历史|哲学|教育|慈善|王室|国王|女王|皇帝|总理|独裁|纳粹|法西斯|共产|苏联|英国|法国|德国|美国|意大利|加拿大|澳大利亚|新西兰|印度|波兰|捷克斯|荷兰|比利时|挪威|希腊|南斯拉夫|埃及|以色列|南非|爱尔兰|苏格兰|威尔士)')
BAD_TITLE = re.compile(r'(statue|statues|bust of|grave|tomb|plaque|building|street|road|bridge|ship|locomotive|engine|\bcar\b|poster|document|letter|signature|stamp|coat of arms|logo|\bmap\b|chart|with (his|her) |and (his|her) |wedding|funeral|group|team|cabinet|conference|meeting|signing|arrival|departure|visit|inspection|parade|ceremony|opening|unveiling)', re.I)
STOP = {'portrait', 'photograph', 'photo', 'painting', 'bust', 'karsh', 'studio', 'official', 'ww2', 'war'}
# 没有 Wikidata 条目或 P18 不适用的人物：手工指定 Commons 文件标题
MANUAL = {
    'hitler': ["Bundesarchiv Bild 183-S33882, Adolf Hitler retouched.jpg", "Adolf Hitler cropped restored.jpg", "Adolf Hitler Berghof-1936.jpg"],
    'queen_elizabeth': ["Queen Elizabeth The Queen Mother - NARA - 174724.jpg", "Queen Elizabeth the Queen Mother portrait.jpg", "Queen Elizabeth in Canada, 1939.jpg"],
    'landemare': ["Women's Land Army 1940s girl.jpg", "Land Army girl 1942.jpg", "A Women's Land Army girl 1940.jpg"],
}
SURNAME_ALIAS = {'halifax': ['halifax', 'wood'], 'beveridge': ['beveridge'], 'c_connor': ['connor'], 'tizard': ['tizard'],
                 'thompson': ['thompson'], 'martin': ['john martin', 'martin'], 'colville': ['colville'], 'moran': ['moran', 'wilson'],
                 'bracken': ['bracken'], 'pound': ['pound'], 'portal': ['portal'], 'ismay': ['ismay'], 'dowding': ['dowding'],
                 'park': ['park'], 'lindemann': ['lindemann', 'cherwell'], 'whittle': ['whittle'], 'mcgowan': ['mcgowan'],
                 'wallis': ['wallis'], 'watson_watt': ['watson-watt', 'watson watt'], 'turing': ['turing'], 'dalton': ['dalton'],
                 'woolton': ['woolton'], 'cripps': ['cripps'], 'duff_cooper': ['duff cooper', 'cooper'], 'sinclair': ['sinclair'],
                 'amery': ['amery'], 'eden': ['eden'], 'greenwood': ['greenwood'], 'bevin': ['bevin'], 'attlee': ['attlee'],
                 'clementine': ['clementine'], 'queen_elizabeth': ['elizabeth'], 'george_vi': ['george vi', 'george'],
                 'lloyd_george': ['lloyd george', 'lloyd-george'], 'reith': ['reith'], 'alan_brooke': ['brooke'], 'hitler': ['hitler'],
                 'mussolini': ['mussolini'], 'goring': ['göring', 'goering'], 'roosevelt': ['roosevelt'], 'de_gaulle': ['de gaulle', 'gaulle'],
                 'de_valera': ['de valera', 'valera'], 'montgomery': ['montgomery'], 'wavell': ['wavell'], 'auchinleck': ['auchinleck'],
                 'cunningham': ['cunningham'], 'somervelle': ['somervelle', 'sommerville'], 'harris': ['harris'], 'leigh_mallory': ['leigh-mallory', 'leigh mallory'],
                 'mountbatten': ['mountbatten'], 'sarah': ['sarah churchill', 'churchill'], 'mary': ['mary churchill', 'churchill'],
                 'randolph': ['randolph churchill', 'churchill'], 'diana': ['diana churchill', 'churchill'], 'marigold': ['marigold'],
                 'winston_jr': ['churchill'], 'beaverbrook': ['beaverbrook', 'aitken'], 'churchill': ['churchill']}


def get(url, params, tries=4):
    err = None
    for i in range(tries):
        try:
            r = S.get(url, params=params, timeout=25)
            if r.status_code == 429:
                time.sleep(6 + 6 * i)
                continue
            r.raise_for_status()
            return r.json()
        except Exception as e:  # noqa
            err = e
            time.sleep(2 + 3 * i)
    raise RuntimeError('请求失败（多为限流 429）: %s %s' % (url, repr(err)[:80]))


def en_from_manifest(pid):
    try:
        items = json.load(open(MANIFEST, encoding='utf-8'))['items']
    except Exception:
        return None
    for it in items:
        if it['id'] == pid and it.get('queries'):
            toks = [t for t in it['queries'][0].split() if not any(c.isdigit() for c in t) and t.lower() not in STOP]
            return ' '.join(toks) or None
    return None


def find_entity(zh_name, en_hint=None):
    def search(term, lang):
        j = get('https://www.wikidata.org/w/api.php', {
            'action': 'wbsearchentities', 'search': term, 'language': lang, 'uselang': lang,
            'format': 'json', 'limit': '6', 'type': 'item'})
        return j.get('search', [])
    if en_hint:
        c = search(en_hint, 'en')
        if c:
            return c[0]['id']
    cands = search(zh_name, 'zh')
    for c in cands:
        if PERSON_HINT.search(c.get('description', '') or ''):
            return c['id']
    return cands[0]['id'] if cands else None


def entity_info(qid):
    j = get('https://www.wikidata.org/w/api.php', {
        'action': 'wbgetentities', 'ids': qid, 'format': 'json', 'props': 'labels|claims', 'languages': 'en'})
    ent = j['entities'][qid]
    en = ent.get('labels', {}).get('en', {}).get('value', '')
    p18 = ''
    for c in ent.get('claims', {}).get('P18', []):
        try:
            p18 = c['mainsnak']['datavalue']['value']
            break
        except Exception:
            pass
    return en, p18


def commons_info(filename):
    j = get('https://commons.wikimedia.org/w/api.php', {
        'action': 'query', 'format': 'json', 'titles': 'File:' + filename, 'prop': 'imageinfo',
        'iiprop': 'url|extmetadata|mime', 'iiurlwidth': '960'})
    for _, pg in j['query']['pages'].items():
        ii = (pg.get('imageinfo') or [None])[0]
        if not ii:
            return None
        em = ii.get('extmetadata', {})
        return {
            'thumb': ii.get('thumburl') or ii.get('url'),
            'page': ii.get('descriptionurl', ''),
            'mime': ii.get('mime', ''),
            'license': (em.get('LicenseShortName', {}).get('value') or '').strip(),
            'artist': re.sub(r'<[^>]+>', '', em.get('Artist', {}).get('value') or '').strip()[:120],
            'date': (em.get('DateTimeOriginal', {}).get('value') or '').strip()[:40],
        }
    return None


def ok_license(lic: str) -> bool:
    l = lic.lower()
    return ('public domain' in l) or l.startswith('pd') or ('cc0' in l) or ('no restrictions' in l)


def commons_search(en_name, pid):
    """Commons 文件检索：标题要含姓氏（或别名），授权要 PD/CC0。返回 [(title, info)]。"""
    keys = SURNAME_ALIAS.get(pid) or [en_name.split()[-1].lower()]
    term = keys[0] if keys[0] != en_name.split()[-1].lower() else en_name
    try:
        j = get('https://commons.wikimedia.org/w/api.php', {
            'action': 'query', 'format': 'json', 'list': 'search', 'srnamespace': '6', 'srlimit': '20',
            'srsearch': '"%s" filetype:bitmap' % term})
    except Exception:
        return []
    out = []
    for hit in j.get('query', {}).get('search', []):
        title = hit['title'][5:]
        low = title.lower()
        if not any(k in low for k in keys):
            continue
        if BAD_TITLE.search(title):
            continue
        out.append(title)
    res = []
    for t in out[:8]:
        ci = commons_info(t)
        if ci and ci['mime'] in ('image/jpeg', 'image/png') and ok_license(ci['license']):
            res.append((t, ci))
        time.sleep(0.6)
    return res


def crop_face(data):
    """cv2 人脸检测后裁成 5:7 半身像；检测不到返回 None。"""
    import cv2, numpy as np
    arr = np.frombuffer(data, np.uint8)
    img = cv2.imdecode(arr, cv2.IMREAD_COLOR)
    if img is None:
        return None, 0
    gray = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY)
    gray = cv2.equalizeHist(gray)
    found = []
    for name, flip in (('haarcascade_frontalface_default.xml', False), ('haarcascade_profileface.xml', False), ('haarcascade_profileface.xml', True)):
        casc = cv2.CascadeClassifier(cv2.data.haarcascades + name)
        g = cv2.flip(gray, 1) if flip else gray
        for (x, y, w, h) in casc.detectMultiScale(g, 1.1, 5, minSize=(int(img.shape[1] * 0.06), int(img.shape[1] * 0.06))):
            if flip:
                x = img.shape[1] - x - w
            found.append((w * h, x, y, w, h))
        if found:
            break
    if not found:
        # 兜底：检测不到人脸（侧脸、画质差）时，取画面中上部 5:7 区域
        H0, W0 = img.shape[:2]
        if min(H0, W0) < 240:
            return None, 0
        cw = min(W0, int(H0 * 5 / 7))
        ch = int(cw * 7 / 5)
        if ch > H0:
            ch = H0
            cw = int(ch * 5 / 7)
        x0 = (W0 - cw) // 2
        y0 = max(0, min(H0 - ch, int(H0 * 0.08)))
        crop = cv2.resize(img[y0:y0 + ch, x0:x0 + cw], (600, 840), interpolation=cv2.INTER_AREA if cw > 600 else cv2.INTER_CUBIC)
        ok, buf = cv2.imencode('.jpg', crop, [cv2.IMWRITE_JPEG_QUALITY, 88])
        return (buf.tobytes() if ok else None), 0
    found.sort(reverse=True)
    _, x, y, w, h = found[0]
    H, W = img.shape[:2]
    cw = min(W, int(w * 3.0))
    ch = int(cw * 7 / 5)
    if ch > H:
        ch = H
        cw = int(ch * 5 / 7)
    cx = x + w // 2
    x0 = max(0, min(W - cw, cx - cw // 2))
    y0 = max(0, min(H - ch, y - int(h * 0.75)))
    crop = img[y0:y0 + ch, x0:x0 + cw]
    crop = cv2.resize(crop, (600, 840), interpolation=cv2.INTER_AREA if crop.shape[1] > 600 else cv2.INTER_CUBIC)
    ok, buf = cv2.imencode('.jpg', crop, [cv2.IMWRITE_JPEG_QUALITY, 88])
    return (buf.tobytes() if ok else None), len(found)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--redo', default='')
    ap.add_argument('--only', default='')
    ap.add_argument('--dry', action='store_true')
    ap.add_argument('--sheet', action='store_true')
    ap.add_argument('--slow', action='store_true')
    a = ap.parse_args()
    redo = set(x for x in a.redo.split(',') if x)
    only = set(x for x in a.only.split(',') if x)
    people = json.load(open(os.path.join(ROOT, 'content', 'data', 'people.json'), encoding='utf-8'))['people']
    cache = json.load(open(CACHE, encoding='utf-8')) if os.path.exists(CACHE) else {}
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(RAW, exist_ok=True)
    lic_rows = [l for l in open(LIC, encoding='utf-8').read().split('\n') if l.strip()] if os.path.exists(LIC) else []
    report = []
    for p in people:
        pid = p.get('portrait') or p['id']
        if only and pid not in only:
            continue
        dst = os.path.join(OUT, pid + '.jpg')
        if os.path.exists(dst) and pid not in redo:
            report.append((pid, 'skip-exists', ''))
            continue
        try:
            en = cache.get(p['id']) or en_from_manifest(pid)
            cands = []
            qid = None
            if pid in MANUAL:
                for t in MANUAL[pid]:
                    ci = commons_info(t)
                    if ci:
                        cands.append((t, ci, 'manual'))
            else:
                try:
                    qid = find_entity(p['name'], en)
                    if qid:
                        en2, p18 = entity_info(qid)
                        en = en2 or en
                        if p18 and not BAD_TITLE.search(p18):
                            ci = commons_info(p18)
                            if ci:
                                cands.append((p18, ci, 'P18'))
                except Exception as e:  # noqa
                    report.append((pid, 'wd-error', repr(e)[:80]))
            if en:
                cache[p['id']] = en
            if not cands or not ok_license(cands[0][1]['license']):
                for t, ci in commons_search(en or p['name'], pid):
                    cands.append((t, ci, 'search'))
            if a.dry:
                report.append((pid, 'would-fetch', ' | '.join('%s [%s] %s' % (t, src, ci['license']) for t, ci, src in cands[:3])))
                continue
            done = False
            for t, ci, src in cands:
                if not ok_license(ci['license']):
                    continue
                data = b''
                for attempt in range(5):
                    try:
                        r = S.get(ci['thumb'], timeout=60)
                        r.raise_for_status()
                        data = r.content
                        break
                    except Exception as e:  # noqa
                        report.append((pid, 'dl-retry', repr(e)[:60]))
                        time.sleep(20 + 20 * attempt)
                if not data:
                    continue
                if len(data) < 8000:
                    continue
                crop, nfaces = crop_face(data)
                if not crop:
                    report.append((pid, 'no-face', t))
                    continue
                open(dst, 'wb').write(crop)
                open(os.path.join(RAW, pid + '.jpg'), 'wb').write(data)
                lic_rows = [l for l in lic_rows if not l.startswith(pid + '\t')]
                lic_rows.append('\t'.join([pid, t, en or p['name'], ci['artist'], ci['date'], ci['page'], ci['license'], src + (' ' + qid if qid else '')]))
                report.append((pid, 'ok', '%s | %s | %s | %s | faces=%d' % (en, t, ci['license'], src, nfaces)))
                done = True
                break
            if not done and not any(r0[0] == pid and r0[1] == 'no-face' for r0 in report):
                report.append((pid, 'no-candidate', en or ''))
        except Exception as e:  # noqa
            report.append((pid, 'ERROR', repr(e)[:120]))
        time.sleep(6.0 if a.slow else 1.2)
    json.dump(cache, open(CACHE, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    if not a.dry:
        open(LIC, 'w', encoding='utf-8').write('\n'.join(lic_rows) + '\n')
    with open(os.path.join(ROOT, 'tools', '_fetch_wd.log'), 'w', encoding='utf-8') as f:
        for pid, st, info in report:
            f.write('%s\t%s\t%s\n' % (pid, st, info))
    print(collections.Counter(st for _, st, _ in report))
    if a.sheet:
        make_sheet()


def make_sheet():
    from PIL import Image, ImageDraw
    files = sorted(f for f in os.listdir(OUT) if f.endswith('.jpg'))
    cols, tw, th = 8, 150, 210
    rows = (len(files) + cols - 1) // cols
    sheet = Image.new('RGB', (cols * tw, rows * (th + 16)), (20, 20, 20))
    d = ImageDraw.Draw(sheet)
    for i, f in enumerate(files):
        try:
            im = Image.open(os.path.join(OUT, f)).convert('RGB').resize((tw, th))
        except Exception:
            continue
        x, y = (i % cols) * tw, (i // cols) * (th + 16)
        sheet.paste(im, (x, y))
        d.text((x + 3, y + th + 2), f[:-4], fill=(230, 230, 230))
    os.makedirs(os.path.join(ROOT, 'assets', '_contact'), exist_ok=True)
    sheet.save(os.path.join(ROOT, 'assets', '_contact', 'portrait_sheet.jpg'), quality=82)
    print('sheet', len(files))


if __name__ == '__main__':
    main()
