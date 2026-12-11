# 手动投放原始照片

自动抓取（Wikimedia Commons）在部分网络环境下不可达。此时：

1. 手动从 Wikimedia Commons / 帝国战争博物馆 / 美国国会图书馆下载**公有领域**照片。
2. 放到 `assets/raw/portraits/<人物 id>.jpg` 或 `assets/raw/backgrounds/<地点 id>.jpg`。
3. 在同目录的 `LICENSES.tsv` 里登记（制表符分隔）：
   `id<TAB>来源页 URL<TAB>作者<TAB>授权<TAB>原始日期`
4. 运行 `python tools/assets/fetch_treat.py --manifest tools/assets/manifest_people.json --kind portrait --force`
   —— 管线会跳过网络，直接做统一的手工上色处理并写入授权登记表。

人物 id 见 `content/data/people.json`，地点 id 见 `content/data/places.json`。
