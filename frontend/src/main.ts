// 入口：样式 → 外壳 → 启动。
import './styles/tokens.css';
import './styles/base.css';
import './styles/shell.css';
import './styles/scene.css';
import './styles/rooms.css';
import './styles/rooms3.css';
import './styles/cabinet.css';
import './styles/v4.css';
import './styles/v5.css';
import { store } from './store';
import { audio } from './audio/engine';
import { App } from './shell/App';

const root = document.getElementById('app');
audio.install();
if (root) {
  // ?skiptitle：自动化测试直接进游戏
  if (new URLSearchParams(location.search).has('skiptitle')) store.setUI({ title: false });
  App(root);
  void store.boot();
}
