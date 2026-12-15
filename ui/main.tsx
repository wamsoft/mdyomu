// mdyomu のまわりの UI（上の帯・左の欄（目次 / ファイル）・下の帯）。本文はアプリ（C++）が帯の間（左の欄の右）に描く。
// 状態はアプリが {"type":"state","value":State} で丸ごと送り、操作は Command を 1 行ずつ返す。
import { createSignal, createEffect, Show, For } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";
import { focusNode, getFocused, pointer, hitFocusable, onScroll } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";

type TocItem = { t: string; l: number };   // 見出し（番号込み）とレベル
type FileItem = { n: string; d: number; dir?: boolean; open?: boolean; cur?: boolean };   // 名前・深さ・フォルダか・開いているか・今の文書か
type RecentItem = { n: string; p: string };   // 名前と置き場所

type State = {
  width: number;      // 窓の大きさ（UI の論理 px）
  height: number;
  top: number;        // 上の帯の高さ
  bottom: number;     // 下の帯の高さ
  title: string;      // 開いている文書の名前
  zoom: number;       // 拡大率（%）
  reflow: boolean;    // 窓の幅で組み直すか
  canBack: boolean;   // リンクで飛ぶ前の位置へ戻れるか
  canForward: boolean;
  sidebar: boolean;   // 目次を出す
  sidebarWidth: number;
  toc: TocItem[];
  current: number;    // 表示の上端にかかっている節（-1 = 無し）
  tab: string;        // 左の欄のタブ（"toc" / "files"）
  folder: string;     // 開いているフォルダの名前（空 = 開いていない）
  files: FileItem[];
  recent: RecentItem[];
  progress: number;   // 読んだ位置（%）
  status: string;     // 下の帯の右（組版の時間・リンク先など）
};

type Command =
  | { type: "open" }
  | { type: "reload" }
  | { type: "back" }
  | { type: "forward" }
  | { type: "sidebar" }
  | { type: "toc"; index: number }
  | { type: "tab"; value: string }
  | { type: "openFolder" }
  | { type: "file"; index: number }
  | { type: "recent"; index: number }
  | { type: "zoom"; step: number }   // +1 / -1、0 で 100%
  | { type: "reflow" };

const initial: State = {
  width: 1280, height: 800, top: 40, bottom: 26,
  title: "", zoom: 100, reflow: false, canBack: false, canForward: false,
  sidebar: true, sidebarWidth: 260, toc: [], current: -1, tab: "toc", folder: "", files: [], recent: [],
  progress: 0, status: "",
};

function Button(props: { label: string; onPress: () => void }) {
  return (
    <View
      class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700 focus:bg-slate-600 active:bg-sky-700"
      focusable
      onPress={props.onPress}
    >
      <Text class="text-sm text-white">{props.label}</Text>
    </View>
  );
}

const ITEM_H = 26;     // 一覧の 1 行の高さ
const TAB_H = 32;      // 左の欄のタブの高さ
const HEAD_H = 34;     // ファイルの欄の見出し（フォルダ名とボタン）の高さ

// 一覧の行の見た目（クラスは文字列のまま書く: コンパイル時にスタイルへ変わる）
function rowClass(current: boolean): string {
  return current
    ? "h-[26] shrink-0 flex-row items-center pr-2 overflow-hidden bg-sky-100 focus:bg-sky-200 active:bg-sky-300"
    : "h-[26] shrink-0 flex-row items-center pr-2 overflow-hidden focus:bg-slate-200 active:bg-sky-200";
}

/**
 * スクロールする一覧（PocketJS にスクロールの箱が無いので、中身を marginT で負にずらす。translateY は描くだけで当たりが動かない）。
 * ホイールは欄の上（x < width、y が top〜top+height）のときだけ取る。follow の行が見えるように追う
 */
function ListPane(props: {
  count: () => number;
  top: () => number;       // 欄の上端（窓の論理 px）
  height: () => number;    // 欄の高さ
  width: () => number;
  follow?: () => number;   // 見えるようにする行（-1 = 無し）
  children: any;
}) {
  const [scroll, setScroll] = createSignal(0);
  const maxScroll = () => Math.max(0, props.count() * ITEM_H - props.height());
  const clamp = (v: number) => Math.min(Math.max(0, v), maxScroll());
  onScroll((e) => {
    if (e.x >= props.width() || e.y < props.top() || e.y >= props.top() + props.height()) return false;
    setScroll(clamp(scroll() + e.dy));
    return true;
  });
  createEffect(() => {
    const cur = props.follow ? props.follow() : -1;
    if (cur < 0) return;
    const y = cur * ITEM_H;
    const sc = scroll();
    if (y < sc) setScroll(clamp(y));
    else if (y + ITEM_H > sc + props.height()) setScroll(clamp(y + ITEM_H - props.height()));
  });
  createEffect(() => setScroll(clamp(scroll())));   // 項目が減ったらはみ出さないように
  return (
    <View class="flex-1 flex-col overflow-hidden">
      <View class="flex-col" style={{ marginT: -scroll() }}>{props.children}</View>
    </View>
  );
}

function TabButton(props: { label: string; active: boolean; onPress: () => void }) {
  return (
    <View
      class={props.active
        ? "flex-1 h-[32] items-center justify-center bg-slate-50 focus:bg-slate-100"
        : "flex-1 h-[32] items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-slate-300"}
      focusable
      onPress={props.onPress}
    >
      <Text class={props.active ? "text-sm text-slate-900 font-bold" : "text-sm text-slate-500"}>{props.label}</Text>
    </View>
  );
}

function SmallButton(props: { label: string; onPress: () => void }) {
  return (
    <View
      class="h-[24] px-2 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
      focusable
      onPress={props.onPress}
    >
      <Text class="text-xs text-slate-700">{props.label}</Text>
    </View>
  );
}

function Sidebar(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const listTop = () => s().top + TAB_H;
  const tocH = () => s().height - s().top - s().bottom - TAB_H;
  const filesTop = () => s().top + TAB_H + HEAD_H;
  const filesH = () => s().height - s().top - s().bottom - TAB_H - HEAD_H;
  const curFile = () => s().files.findIndex((f) => f.cur);

  return (
    <View class="flex-row overflow-hidden" style={{ width: s().sidebarWidth }}>
    <View class="flex-1 flex-col bg-slate-50 overflow-hidden">
      <View class="h-[32] shrink-0 flex-row">
        <TabButton label="目次" active={s().tab !== "files"} onPress={() => props.send({ type: "tab", value: "toc" })} />
        <TabButton label="ファイル" active={s().tab === "files"} onPress={() => props.send({ type: "tab", value: "files" })} />
      </View>
      <Show when={s().tab !== "files"}>
        <ListPane count={() => s().toc.length} top={listTop} height={tocH} width={() => s().sidebarWidth}
                  follow={() => s().current}>
          <For each={s().toc}>
            {(it, i) => (
              <View
                class={rowClass(i() === s().current)}
                style={{ paddingL: 10 + (Math.max(1, it.l) - 1) * 14 }}
                focusable
                onPress={() => props.send({ type: "toc", index: i() })}
              >
                <Text class={it.l <= 1 ? "text-sm text-slate-900 font-bold" : "text-sm text-slate-700"}>{it.t}</Text>
              </View>
            )}
          </For>
        </ListPane>
      </Show>
      <Show when={s().tab === "files"}>
        <View class="h-[34] shrink-0 flex-row items-center gap-2 px-2">
          <View class="flex-1 min-w-0 overflow-hidden">
            <Text class="text-sm text-slate-900 font-bold">{s().folder !== "" ? s().folder : "最近使ったもの"}</Text>
          </View>
          <SmallButton label="フォルダを開く" onPress={() => props.send({ type: "openFolder" })} />
        </View>
        <Show when={s().folder !== ""}>
          <ListPane count={() => s().files.length} top={filesTop} height={filesH} width={() => s().sidebarWidth}
                    follow={curFile}>
            <For each={s().files}>
              {(f, i) => (
                <View
                  class={rowClass(!!f.cur)}
                  style={{ paddingL: 8 + f.d * 14 }}
                  focusable
                  onPress={() => props.send({ type: "file", index: i() })}
                >
                  <Text class={f.dir ? "text-sm text-slate-900 font-bold" : "text-sm text-slate-700"}>
                    {f.dir ? (f.open ? "▾ " : "▸ ") + f.n : f.n}
                  </Text>
                </View>
              )}
            </For>
          </ListPane>
        </Show>
        <Show when={s().folder === ""}>
          <ListPane count={() => s().recent.length * 2} top={filesTop} height={filesH} width={() => s().sidebarWidth}>
            <For each={s().recent}>
              {(r, i) => (
                <View
                  class="h-[52] shrink-0 flex-col justify-center px-2 overflow-hidden focus:bg-slate-200 active:bg-sky-200"
                  focusable
                  onPress={() => props.send({ type: "recent", index: i() })}
                >
                  <Text class="text-sm text-slate-900">{r.n}</Text>
                  <Text class="text-xs text-slate-500">{r.p}</Text>
                </View>
              )}
            </For>
          </ListPane>
        </Show>
      </Show>
    </View>
    {/* 本文との境（border-r は PocketJS に無いので 1px の箱） */}
    <View class="w-[1] bg-slate-300" />
    </View>
  );
}

function App() {
  const [s, setS] = createSignal<State>(initial);
  const overlay = connectOverlay<State, Command>((v) => setS({ ...initial, ...v }));
  const send = (c: Command) => overlay.send(c);

  // マウスを動かしたら、その下のフォーカスできるもの（ボタン・目次の行）にフォーカスを移す（ホバー）
  let lastPx = NaN, lastPy = NaN;
  onFrame(() => {
    const p = pointer();
    if (!p || (p.x === lastPx && p.y === lastPy)) return;
    lastPx = p.x; lastPy = p.y;
    const f = hitFocusable(p.x, p.y);
    if (f && f !== getFocused()) focusNode(f);
  });

  return (
    <View class="absolute left-0 top-0 flex-col" style={{ width: s().width, height: s().height }}>
      {/* 上の帯 */}
      <View class="flex-row items-center gap-2 px-2 bg-slate-800" style={{ height: s().top }}>
        <Button label="☰" onPress={() => send({ type: "sidebar" })} />
        <Button label="開く" onPress={() => send({ type: "open" })} />
        <Button label="読み直す" onPress={() => send({ type: "reload" })} />
        <Show when={s().canBack}>
          <Button label="← 戻る" onPress={() => send({ type: "back" })} />
        </Show>
        <Show when={s().canForward}>
          <Button label="進む →" onPress={() => send({ type: "forward" })} />
        </Show>
        <View class="flex-1 min-w-0 items-center justify-center overflow-hidden">
          <Text class="text-base text-white font-bold">{s().title}</Text>
        </View>
        <Button label="−" onPress={() => send({ type: "zoom", step: -1 })} />
        <View class="w-[56] shrink-0 items-center justify-center">
          <Text class="text-sm text-slate-200">{s().zoom}%</Text>
        </View>
        <Button label="＋" onPress={() => send({ type: "zoom", step: 1 })} />
        <Button label="100%" onPress={() => send({ type: "zoom", step: 0 })} />
        <View
          class={s().reflow
            ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500 active:bg-sky-700"
            : "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700 focus:bg-slate-600 active:bg-sky-700"}
          focusable
          onPress={() => send({ type: "reflow" })}
        >
          <Text class="text-sm text-white">リフロー</Text>
        </View>
      </View>
      {/* 目次と本文（本文はアプリが描く。当たりを取らないように何も置かない） */}
      <View class="flex-1 flex-row overflow-hidden">
        <Show when={s().sidebar}>
          <Sidebar s={s} send={send} />
        </Show>
        <View class="flex-1" />
      </View>
      {/* 下の帯 */}
      <View class="flex-row items-center gap-3 px-3 bg-slate-200" style={{ height: s().bottom }}>
        <Text class="text-xs text-slate-700">{s().progress}%</Text>
        <Text class="text-xs text-slate-700">{s().reflow ? "リフロー" : "固定幅"}</Text>
        <View class="flex-1" />
        <Text class="text-xs text-slate-600">{s().status}</Text>
      </View>
    </View>
  );
}

mount(() => <App />);
