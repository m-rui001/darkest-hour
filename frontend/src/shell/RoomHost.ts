// 房间宿主：四个房间的容器与标题栏。
import type { State } from '../types';
import type { Component } from '../store';
import { store, ROOMS, memo, type RoomId } from '../store';
import { h } from '../dom';
import { MapRoom } from '../rooms/MapRoom';
import { StudyRoom } from '../rooms/StudyRoom';
import { CabinetRoom } from '../rooms/CabinetRoom';
import { ChartwellRoom } from '../rooms/ChartwellRoom';
import { FocusRoom } from '../rooms/FocusRoom';
import { DiaryRoom } from '../rooms/DiaryRoom';

export function RoomHost(): Component {
  const head = h('header.room__head');
  const rooms = {
    map: MapRoom(),
    focus: FocusRoom(),
    cabinet: CabinetRoom(),
    study: StudyRoom(),
    chartwell: ChartwellRoom(),
    diary: DiaryRoom(),
  };
  const body = h('div.room__body.room__body--full', null, rooms.map.el, rooms.focus.el, rooms.cabinet.el, rooms.study.el, rooms.chartwell.el, rooms.diary.el);
  const el = h('main.room.paper', { role: 'tabpanel' }, h('div.room__frame', null, head, body));

  let lastRoom: RoomId | null = null;

  return {
    el,
    update() {
      const s: State | null = store.state;
      if (!s) return;
      const def = ROOMS.find((r) => r.id === store.ui.room) ?? ROOMS[0];
      memo(head, def.id, () => [
        h('div.room__title', null, h('h2.t-display', null, def.zh), h('span.room__en.t-type', null, def.en)),
      ]);
      for (const id of Object.keys(rooms) as RoomId[]) {
        const room = rooms[id];
        room.el.hidden = id !== def.id;
        if (id !== def.id) continue;
        if (lastRoom !== id) {
          // 换房间：淡入 + 轻微上浮（只用平移和透明度，不缩放——地图画布按 getBoundingClientRect 量尺寸）
          lastRoom = id;
          room.el.classList.remove('is-entering');
          void room.el.offsetWidth;
          room.el.classList.add('is-entering');
        }
        room.update();
      }
    },
  };
}
