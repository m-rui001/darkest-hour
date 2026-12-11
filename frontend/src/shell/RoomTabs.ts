// 房间切换：地图室 / 内阁 / 书房 / 查特韦尔。右侧显示当前局势摘要与数据来源。
import type { Component } from '../store';
import { store, ROOMS, memo, type RoomId } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';

export function RoomTabs(): Component {
  const tabs = h('div.rooms__tabs', { role: 'tablist', 'aria-label': '房间' });
  const aside = h('div.rooms__aside');
  const el = h('nav.rooms', null, tabs, aside);

  function pick(id: RoomId): void {
    store.setUI({ room: id });
  }

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      const cur = store.ui.room;
      memo(tabs, cur, () =>
        ROOMS.map((r) =>
          h(
            'button.room-tab',
            {
              type: 'button',
              role: 'tab',
              class: r.id === cur ? 'is-active' : '',
              'aria-selected': String(r.id === cur),
              onClick: () => pick(r.id),
            },
            h('span.room-tab__icon', null, icon(r.icon)),
            h('span.room-tab__text', null, h('span.room-tab__zh', null, r.zh), h('span.room-tab__en.t-type', null, r.en)),
          ),
        ),
      );

      const pending = s.box.filter((b) => b.requires_decision).length;
      const unread = s.box.filter((b) => !b.read).length;
      const signs = s.mind.warning_signs.map((w) => w.zh).join('、');
      memo(aside, `${pending}|${unread}|${signs}|${store.ui.mode}`, () => [
        h('span.rooms__chip', { class: pending ? 'is-alert' : '' }, h('span.rooms__chip-k', null, '待决'), h('span.rooms__chip-v.t-num', null, String(pending))),
        h('span.rooms__chip', null, h('span.rooms__chip-k', null, '未读'), h('span.rooms__chip-v.t-num', null, String(unread))),
        signs ? h('span.rooms__sign', null, icon('warning'), h('span.t-kai', null, `先兆：${signs}`)) : null,
        h('span.rooms__mode.t-type', {
          class: store.ui.mode === 'mock' ? 'is-mock' : '',
          title: store.ui.mode === 'mock' ? '后端未连接，正在使用离线演示数据' : '已连接 C++ 核心',
        }, store.ui.mode === 'mock' ? '离线演示数据' : `核心 v${s.game.version}`),
      ]);
    },
  };
}
