// 程序化音频（WebAudio，零资产）。
// 氛围垫音：两个失谐正弦 + 低通，音量随 mind.valence 变化；
// 音效：打字机咔嗒、翻页、盖章、电报哔声、空袭警报（flag.blitz 时偶发，低音量）。
// 首次用户交互后才创建/恢复 AudioContext。静音状态存 localStorage。
// 配乐：assets/music/*.mp3 整首 fetch 后用 WebAudio 解码播放（不用 <audio> 元素，浏览器不会弹"下载音频"）。
import type { State } from '../types';

const KEY = 'dh.audio.muted';
const MUSIC_KEY = 'dh.audio.music';
const MUSIC_DIR = '/assets/music/';
/** 剧本里的 @music id → 音频文件 id；文件缺失时按 fallback 依次尝试。 */
const TRACK_ALIAS: Record<string, string> = {
  theme_darkest_hour: 'darkest_hour',
  theme_black_dog: 'black_dog',
  theme_mania: 'mania',
  theme_depression: 'depression',
  theme_war: 'war',
  theme_family: 'family',
  theme_politics: 'politics',
};
const TRACK_FALLBACK: Record<string, string> = {
  // 只有确实不存在的曲目才需要回退；mania / depression / war / family / politics 都已经有文件了
  room_cabinet: 'darkest_hour',
};

function readMuted(): boolean {
  try {
    return localStorage.getItem(KEY) === '1';
  } catch {
    return false;
  }
}

function readMusicVol(): number {
  try {
    const v = parseFloat(localStorage.getItem(MUSIC_KEY) ?? '');
    return Number.isFinite(v) ? Math.max(0, Math.min(1, v)) : 0.5;
  } catch {
    return 0.5;
  }
}

class AudioEngine {
  private ctx: AudioContext | null = null;
  private master: GainNode | null = null;
  private padGain: GainNode | null = null;
  private padFilter: BiquadFilterNode | null = null;
  private muted = readMuted();
  private lastType = 0;
  private sirenTimer: number | null = null;
  private blitz = false;
  private valence = 0;
  private installed = false;
  private musicVol = readMusicVol();

  /** 安装首次交互解锁（只装一次）。 */
  install(): void {
    if (this.installed) return;
    this.installed = true;
    const unlock = (): void => this.unlock();
    window.addEventListener('pointerdown', unlock, { passive: true });
    window.addEventListener('keydown', unlock);
  }

  unlock(): void {
    if (this.muted) return;
    if (!this.ctx) {
      const Ctor = window.AudioContext ?? (window as unknown as { webkitAudioContext?: typeof AudioContext }).webkitAudioContext;
      if (!Ctor) return;
      try {
        this.ctx = new Ctor();
      } catch {
        return;
      }
      this.master = this.ctx.createGain();
      this.master.gain.value = 0.9;
      this.master.connect(this.ctx.destination);
      this.startPad();
    }
    if (this.ctx.state === 'suspended') void this.ctx.resume();
    // 首次交互前没有 AudioContext；解锁后把当前曲目起播
    if (this.musicId && !this.musicNode && !this.muted) {
      const serial = ++this.playSerial;
      void this.startMusic(this.musicId, this.musicId, serial, TRACK_FALLBACK[this.musicId]);
    }
  }

  isMuted(): boolean {
    return this.muted;
  }

  musicVolume(): number {
    return this.musicVol;
  }

  setMusicVolume(v: number): void {
    this.musicVol = Math.max(0, Math.min(1, v));
    try {
      localStorage.setItem(MUSIC_KEY, String(this.musicVol));
    } catch {
      /* 忽略 */
    }
    if (this.musicGain && this.ctx) this.musicGain.gain.setTargetAtTime(this.musicVol * 0.6, this.ctx.currentTime, 0.1);
  }

  // ---- 配乐（assets/music/<id>.mp3） ----
  // 用 WebAudio 解码后播放，不用 <audio> 元素：浏览器不会弹"下载音频"，也不会出现多个元素同时响。
  // 同一时刻只有一条 BufferSource 在播；按曲目池自动轮播，切池时若当前曲目不在新池内则淡出切换。
  private musicId: string | null = null;
  private musicNode: AudioBufferSourceNode | null = null;
  private musicGain: GainNode | null = null;
  private musicFile: string | null = null;
  private musicPool: string[] = [];
  private musicPoolKey = '';
  private poolIndex = 0;
  private playSerial = 0;
  private buffers = new Map<string, AudioBuffer>();

  private loading = new Map<string, Promise<AudioBuffer | null>>();

  /** 取（必要时下载 + 解码）一首曲子。同一首并发请求只解码一次：解锁音频与切房间会同时触发。 */
  private loadBuffer(file: string): Promise<AudioBuffer | null> {
    const hit = this.buffers.get(file);
    if (hit) return Promise.resolve(hit);
    const pend = this.loading.get(file);
    if (pend) return pend;
    const ctx = this.ctx;
    if (!ctx) return Promise.resolve(null);
    const p = (async (): Promise<AudioBuffer | null> => {
      try {
        const res = await fetch(`${MUSIC_DIR}${file}.mp3`);
        if (!res.ok) throw new Error(String(res.status));
        const buf = await ctx.decodeAudioData(await res.arrayBuffer());
        this.buffers.set(file, buf);
        // 解码后的 PCM 很占内存（一首 4 分钟立体声约 40–80 MB）：最多留 2 首，多的丢掉
        while (this.buffers.size > 2) {
          const oldest = this.buffers.keys().next().value as string;
          if (oldest === file) break;
          this.buffers.delete(oldest);
        }
        return buf;
      } catch {
        return null;
      } finally {
        this.loading.delete(file);
      }
    })();
    this.loading.set(file, p);
    return p;
  }

  private async startMusic(id: string, file: string, serial: number, fallback?: string, depth = 0): Promise<void> {
    const ctx = this.ctx;
    if (!ctx || !this.master || this.muted) return;
    const buf = await this.loadBuffer(file);
    if (this.playSerial !== serial || this.musicId !== id || this.muted) return;   // 加载期间又换了曲目或已停播
    if (!buf) {
      if (fallback && depth < 2) {
        await this.startMusic(id, fallback, serial, undefined, depth + 1);
        return;
      }
      this.applyPad();
      return;
    }
    if (this.musicNode && this.musicFile === file) return;   // 已经在放这一首
    if (this.musicNode) this.releaseNode(0.8);
    const node = ctx.createBufferSource();
    node.buffer = buf;
    node.loop = false;
    const g = ctx.createGain();
    g.gain.value = 0;
    g.gain.setTargetAtTime(this.musicVol * 0.6, ctx.currentTime, 0.7);
    node.connect(g).connect(this.master);
    node.onended = () => {
      if (this.musicNode !== node || this.muted) return;
      this.musicNode = null;
      this.musicGain = null;
      this.musicFile = null;
      try {
        node.disconnect();
        g.disconnect();
        node.buffer = null;
      } catch {
        /* 忽略 */
      }
      const next = this.nextInPool(id);
      if (!next) {
        this.applyPad();
        return;
      }
      this.musicId = next;
      const nextSerial = ++this.playSerial;
      void this.startMusic(next, next, nextSerial, TRACK_FALLBACK[next]);
    };
    node.start();
    this.musicNode = node;
    this.musicGain = g;
    this.musicFile = file;
    this.applyPad();
  }

  /** 取同池下一首；单曲池或外部指定单曲则自然重播本首。 */
  private nextInPool(finishedId: string): string | null {
    if (this.musicPool.length > 0) {
      const idx = this.musicPool.indexOf(finishedId);
      this.poolIndex = ((idx >= 0 ? idx : this.poolIndex) + 1) % this.musicPool.length;
      return this.musicPool[this.poolIndex] ?? finishedId;
    }
    return finishedId;
  }

  /** 淡出并释放当前在播节点，不改动 playSerial（供内部替换节点与 stopMusic 共用）。 */
  private releaseNode(fadeSec = 1.2): void {
    const node = this.musicNode;
    const g = this.musicGain;
    this.musicNode = null;
    this.musicGain = null;
    this.musicFile = null;
    if (!node || !g || !this.ctx) return;
    node.onended = null;   // 必须先清回调，否则淡出停播会触发 onended 误切曲
    const t = this.ctx.currentTime;
    g.gain.cancelScheduledValues(t);
    g.gain.setTargetAtTime(0, t, fadeSec / 3);
    window.setTimeout(() => {
      try {
        node.stop();
        node.disconnect();
        g.disconnect();
        node.buffer = null;   // 断开引用：否则解码出来的 PCM 一直不释放（长时间游玩会吃掉几个 GB）
      } catch {
        /* 忽略 */
      }
    }, fadeSec * 1000 + 200);
  }

  private stopMusic(fadeSec = 1.2): void {
    this.playSerial++;
    this.releaseNode(fadeSec);
  }

  /** 切换配乐；id 为 null 时淡出。 */
  setTrack(id: string | null): void {
    if (id === this.musicId && (id === null || this.musicNode || this.loading.has(id))) return;
    this.musicId = id;
    this.stopMusic();
    this.applyPad();
    if (!id || this.muted || !this.ctx) return;
    const serial = this.playSerial;
    void this.startMusic(id, id, serial, TRACK_FALLBACK[id]);
  }

  /** 切换曲目池：当前在播曲目已在池中时无缝续播，等本首播完自动轮到下一首。 */
  private setPool(pool: string[]): void {
    const list = pool.filter(Boolean);
    if (!list.length) {
      this.musicPool = [];
      this.musicPoolKey = '';
      this.poolIndex = 0;
      this.setTrack(null);
      return;
    }
    const key = list.join('|');
    if (key === this.musicPoolKey) {
      if (this.musicId && !this.musicNode && !this.loading.has(this.musicId) && !this.muted && this.ctx) {
        const serial = ++this.playSerial;
        void this.startMusic(this.musicId, this.musicId, serial, TRACK_FALLBACK[this.musicId]);
      }
      return;
    }
    this.musicPool = list;
    this.musicPoolKey = key;
    if (this.musicId && list.includes(this.musicId)) {
      this.poolIndex = list.indexOf(this.musicId);
      if (!this.musicNode && !this.loading.has(this.musicId) && !this.muted && this.ctx) {
        const serial = ++this.playSerial;
        void this.startMusic(this.musicId, this.musicId, serial, TRACK_FALLBACK[this.musicId]);
      }
      return;
    }
    this.poolIndex = 0;
    this.setTrack(list[0]);
  }

  /** 当前是否在放配乐（测试与调试用）。 */
  isMusicPlaying(): boolean {
    return !!this.musicNode;
  }

  /** 当前配乐的文件 id。 */
  currentTrack(): string | null {
    return this.musicId;
  }

  /** 标题 / 结局 / 剧本 @music / 情绪发作 / 本土危局 / 房间语境 → 对应曲目池（覆盖全部 19 首）。 */
  private resolvePool(s: State, room?: string, title?: boolean): string[] {
    if (title) return ['darkest_hour', 'crisis'];
    if (s.endings?.current) {
      return s.endings.current === 'victory' ? ['victory_dawn', 'ending'] : ['ending', 'grief_elegy'];
    }
    const m = s.scene?.music;
    if (m) return [TRACK_ALIAS[m] ?? m];
    // 发作期：没有场景指定配乐时，情绪决定曲目池
    const ep = s.mind?.episode ?? '';
    if (ep === 'mania' || ep === 'hypomania' || ep === 'prodrome_mania') return ['mania', 'war_advance'];
    if (ep === 'depression' || ep === 'prodrome_depression' || ep === 'mixed' || ep === 'psychotic') {
      return ['depression', 'black_dog', 'melancholy', 'grief_elegy'];
    }
    const f = s.flags ?? {};
    if (f.sealion_launched || f.britain_divided || f.blitz) {
      return ['crisis', 'war_blitz', 'darkest_hour'];
    }
    switch (room) {
      case 'map': {
        const year = parseInt((s.time?.date ?? '').slice(0, 4), 10) || 1940;
        if (f.overlord_launched || f.alamein_won || year >= 1944) return ['war_advance', 'war', 'room_map'];
        return ['war', 'room_map', 'war_blitz'];
      }
      case 'study': {
        const night = s.time?.phase === 'night' || s.time?.phase === 'evening';
        return night ? ['study_night', 'room_study', 'melancholy'] : ['room_study', 'study_night'];
      }
      case 'chartwell':
        return ['room_chartwell', 'family'];
      case 'cabinet': {
        const tense = (s.headline?.cabinet_unity ?? 50) < 42 || !!f.britain_divided || (s.crises?.length ?? 0) > 0;
        return tense ? ['cabinet_tense', 'politics', 'crisis'] : ['politics', 'cabinet_tense'];
      }
      default:
        return ['darkest_hour', 'crisis'];
    }
  }

  setMuted(m: boolean): void {
    this.muted = m;
    try {
      localStorage.setItem(KEY, m ? '1' : '0');
    } catch {
      /* 忽略：隐私模式下无法写入 */
    }
    if (m) {
      if (this.master && this.ctx) this.master.gain.setTargetAtTime(0, this.ctx.currentTime, 0.05);
      if (this.sirenTimer !== null) {
        window.clearTimeout(this.sirenTimer);
        this.sirenTimer = null;
      }
      this.stopMusic(0.4);
    } else {
      this.unlock();
      if (this.master && this.ctx) this.master.gain.setTargetAtTime(0.9, this.ctx.currentTime, 0.05);
      const id = this.musicId;
      this.musicId = null;
      this.setTrack(id);
    }
  }

  // ---- 氛围垫音 ----
  private startPad(): void {
    const ctx = this.ctx;
    if (!ctx || !this.master) return;
    const filter = ctx.createBiquadFilter();
    filter.type = 'lowpass';
    filter.frequency.value = 420;
    filter.Q.value = 0.7;
    const gain = ctx.createGain();
    gain.gain.value = 0.0001;
    // 两个失谐正弦（55Hz / 55.6Hz）产生缓慢拍频
    for (const f of [55, 55.6, 110.4]) {
      const osc = ctx.createOscillator();
      osc.type = 'sine';
      osc.frequency.value = f;
      const g = ctx.createGain();
      g.gain.value = f > 100 ? 0.25 : 0.6;
      osc.connect(g).connect(filter);
      osc.start();
    }
    filter.connect(gain).connect(this.master);
    this.padFilter = filter;
    this.padGain = gain;
    this.applyPad();
  }

  private applyPad(): void {
    const ctx = this.ctx;
    if (!ctx || !this.padGain || !this.padFilter) return;
    // valence −1..1 → 音量 0.05..0.16；抑郁时更暗（低通更低）；有配乐时垫音退到背景
    const v = Math.max(-1, Math.min(1, this.valence));
    const vol = (0.05 + ((v + 1) / 2) * 0.11) * (this.musicNode ? 0.3 : 1);
    const cut = 240 + ((v + 1) / 2) * 520;
    this.padGain.gain.setTargetAtTime(vol, ctx.currentTime, 1.2);
    this.padFilter.frequency.setTargetAtTime(cut, ctx.currentTime, 1.2);
  }

  /** 每次状态更新调用：同步垫音、配乐与警报。 */
  sync(s: State, room?: string, title?: boolean): void {
    this.valence = s.mind.valence;
    this.applyPad();
    this.setPool(this.resolvePool(s, room, title));
    const blitz = !!s.flags?.blitz;
    if (blitz !== this.blitz) {
      this.blitz = blitz;
      if (blitz) this.scheduleSiren(6000);
      else if (this.sirenTimer !== null) {
        window.clearTimeout(this.sirenTimer);
        this.sirenTimer = null;
      }
    }
  }

  // ---- 音效 ----
  private blip(freq: number, dur: number, vol: number, type: OscillatorType = 'sine', slideTo?: number): void {
    const ctx = this.ctx;
    if (!ctx || !this.master || this.muted || ctx.state !== 'running') return;
    const t = ctx.currentTime;
    const osc = ctx.createOscillator();
    osc.type = type;
    osc.frequency.setValueAtTime(freq, t);
    if (slideTo) osc.frequency.exponentialRampToValueAtTime(slideTo, t + dur);
    const g = ctx.createGain();
    g.gain.setValueAtTime(0.0001, t);
    g.gain.exponentialRampToValueAtTime(vol, t + 0.004);
    g.gain.exponentialRampToValueAtTime(0.0001, t + dur);
    osc.connect(g).connect(this.master);
    osc.start(t);
    osc.stop(t + dur + 0.02);
  }

  private noise(dur: number, vol: number, freq: number, q = 1): void {
    const ctx = this.ctx;
    if (!ctx || !this.master || this.muted || ctx.state !== 'running') return;
    const n = Math.max(1, Math.floor(ctx.sampleRate * dur));
    const buf = ctx.createBuffer(1, n, ctx.sampleRate);
    const data = buf.getChannelData(0);
    for (let i = 0; i < n; i++) data[i] = (Math.random() * 2 - 1) * (1 - i / n);
    const src = ctx.createBufferSource();
    src.buffer = buf;
    const f = ctx.createBiquadFilter();
    f.type = 'bandpass';
    f.frequency.value = freq;
    f.Q.value = q;
    const g = ctx.createGain();
    g.gain.value = vol;
    src.connect(f).connect(g).connect(this.master);
    src.start();
  }

  /** 打字机咔嗒（内部限流）。 */
  type(): void {
    const now = performance.now();
    if (now - this.lastType < 42) return;
    this.lastType = now;
    this.noise(0.018, 0.09, 2400 + Math.random() * 900, 3);
  }

  /** 翻页。 */
  page(): void {
    this.noise(0.16, 0.07, 1400, 0.8);
  }

  /** 盖章（选择选项）。 */
  stamp(): void {
    this.noise(0.07, 0.2, 260, 1.2);
    this.blip(120, 0.09, 0.16, 'triangle', 70);
  }

  /** 电报哔声（红盒子新件）。 */
  telegram(): void {
    this.blip(880, 0.07, 0.06, 'square');
    window.setTimeout(() => this.blip(880, 0.07, 0.06, 'square'), 110);
    window.setTimeout(() => this.blip(1175, 0.1, 0.06, 'square'), 220);
  }

  /** 空袭警报：低音量、偶发。 */
  private siren(): void {
    const ctx = this.ctx;
    if (!ctx || !this.master || this.muted || ctx.state !== 'running') return;
    const t = ctx.currentTime;
    const dur = 5.5;
    const osc = ctx.createOscillator();
    osc.type = 'sawtooth';
    osc.frequency.setValueAtTime(300, t);
    osc.frequency.linearRampToValueAtTime(520, t + dur * 0.5);
    osc.frequency.linearRampToValueAtTime(300, t + dur);
    const f = ctx.createBiquadFilter();
    f.type = 'lowpass';
    f.frequency.value = 900;
    const g = ctx.createGain();
    g.gain.setValueAtTime(0.0001, t);
    g.gain.linearRampToValueAtTime(0.035, t + 1.4);
    g.gain.linearRampToValueAtTime(0.035, t + dur - 1.4);
    g.gain.linearRampToValueAtTime(0.0001, t + dur);
    osc.connect(f).connect(g).connect(this.master);
    osc.start(t);
    osc.stop(t + dur + 0.05);
  }

  private scheduleSiren(delay: number): void {
    if (this.sirenTimer !== null) window.clearTimeout(this.sirenTimer);
    this.sirenTimer = window.setTimeout(() => {
      this.sirenTimer = null;
      if (!this.blitz || this.muted) return;
      this.siren();
      this.scheduleSiren(45000 + Math.random() * 60000);
    }, delay);
  }
}

export const audio = new AudioEngine();
