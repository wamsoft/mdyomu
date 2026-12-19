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
  lang: string;       // UI の言語（"ja" / "en"）
  theme: string;      // 配色（"light" / "sepia" / "dark"）
  settingsOpen: boolean;
  settings: Settings;
  find: Find;         // 検索欄（文字はアプリが受けて送ってくる）
  paged: boolean;     // ページ単位で表示している
  page: number;       // 表示しているページ（1 始まり）
  pages: number;
  pageLast: number;      // 見開きで見ている段の最後のページ
  spread: boolean;       // 見開きの設定
  spreadActive: boolean; // 見開きで並べている（縦置きの判型のときだけ）
  text: boolean;         // プレーンテキスト（.txt）を開いている
  encoding: string;      // .txt の文字コード（判定したもの）
  textEncoding: string;  // .txt の文字コードの選択（auto = 判定）
};

type FindItem = { pre: string; hit: string; post: string };   // 当たりと前後の文字
type Find = {
  open: boolean; query: string; preedit: string; count: number; current: number;
  list: boolean; items: FindItem[]; ignoreCase: boolean;
};

type Settings = {
  lang: string; theme: string; font: string; size: number; lineHeight: number;
  view: string; writing: string; paper: string; spread: boolean; spreadCover: boolean;
  textFormat: string; textWriting: string;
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
  | { type: "reflow" }
  | { type: "settings"; open?: boolean }
  | { type: "view" }
  | { type: "exportPdf" }
  | { type: "spread" }
  | { type: "find"; open: boolean; clear?: boolean }
  | { type: "findStep"; back: boolean }
  | { type: "findHit"; index: number }
  | { type: "findList" }
  | { type: "findCase" }
  | { type: "set"; key: string; value: string | number };

const initial: State = {
  width: 1280, height: 800, top: 40, bottom: 26,
  title: "", zoom: 100, reflow: false, canBack: false, canForward: false,
  sidebar: true, sidebarWidth: 260, toc: [], current: -1, tab: "toc", folder: "", files: [], recent: [],
  progress: 0, status: "", lang: "ja", theme: "light", settingsOpen: false,
  settings: { lang: "auto", theme: "light", font: "auto", size: 0, lineHeight: 0, view: "scroll", writing: "auto", paper: "auto", spread: false, spreadCover: true,
              textFormat: "text", textWriting: "vertical" },
  find: { open: false, query: "", preedit: "", count: 0, current: -1, list: false, items: [], ignoreCase: true },
  paged: false, page: 0, pages: 0, pageLast: 0, spread: false, spreadActive: false,
  text: false, encoding: "", textEncoding: "auto",
};

// UI の言語（アプリが決めた lang に従う）
const [lang, setLang] = createSignal("ja");
const [modal, setModal] = createSignal(false);   // ダイアログを出している（一覧はホイールを取らない）
const tr = (ja: string, en: string) => (lang() === "en" ? en : ja);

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
function rowClass(current: boolean, dark: boolean): string {
  if (dark) {
    return current
      ? "h-[26] shrink-0 flex-row items-center pr-2 overflow-hidden bg-sky-900 focus:bg-sky-800 active:bg-sky-700"
      : "h-[26] shrink-0 flex-row items-center pr-2 overflow-hidden focus:bg-slate-700 active:bg-sky-900";
  }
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
  left?: () => number;     // 欄の左端（既定 0）
  itemH?: number;          // 行の高さ（既定 ITEM_H）
  children: any;
}) {
  const [scroll, setScroll] = createSignal(0);
  const rowH = () => props.itemH ?? ITEM_H;
  const maxScroll = () => Math.max(0, props.count() * rowH() - props.height());
  const clamp = (v: number) => Math.min(Math.max(0, v), maxScroll());
  onScroll((e) => {
    if (modal() || e.x >= props.width() || (props.left && e.x < props.left()) || e.y < props.top() || e.y >= props.top() + props.height()) return false;
    setScroll(clamp(scroll() + e.dy));
    return true;
  });
  createEffect(() => {
    const cur = props.follow ? props.follow() : -1;
    if (cur < 0) return;
    const y = cur * rowH();
    const sc = scroll();
    if (y < sc) setScroll(clamp(y));
    else if (y + rowH() > sc + props.height()) setScroll(clamp(y + rowH() - props.height()));
  });
  createEffect(() => setScroll(clamp(scroll())));   // 項目が減ったらはみ出さないように
  return (
    <View class="flex-1 flex-col overflow-hidden">
      <View class="flex-col" style={{ marginT: -scroll() }}>{props.children}</View>
    </View>
  );
}

function TabButton(props: { label: string; active: boolean; dark: boolean; onPress: () => void }) {
  const cls = () => props.dark
    ? (props.active
      ? "flex-1 h-[32] items-center justify-center bg-slate-900 focus:bg-slate-800"
      : "flex-1 h-[32] items-center justify-center bg-slate-800 focus:bg-slate-700 active:bg-slate-700")
    : (props.active
      ? "flex-1 h-[32] items-center justify-center bg-slate-50 focus:bg-slate-100"
      : "flex-1 h-[32] items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-slate-300");
  const textCls = () => props.dark
    ? (props.active ? "text-sm text-slate-100 font-bold" : "text-sm text-slate-400")
    : (props.active ? "text-sm text-slate-900 font-bold" : "text-sm text-slate-500");
  return (
    <View class={cls()} focusable onPress={props.onPress}>
      <Text class={textCls()}>{props.label}</Text>
    </View>
  );
}

function SmallButton(props: { label: string; dark: boolean; onPress: () => void }) {
  return (
    <View
      class={props.dark
        ? "h-[24] px-2 shrink-0 rounded-md items-center justify-center bg-slate-700 focus:bg-slate-600 active:bg-sky-800"
        : "h-[24] px-2 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"}
      focusable
      onPress={props.onPress}
    >
      <Text class={props.dark ? "text-xs text-slate-200" : "text-xs text-slate-700"}>{props.label}</Text>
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
  const dark = () => s().theme === "dark";
  const strong = () => (dark() ? "text-sm text-slate-100 font-bold" : "text-sm text-slate-900 font-bold");
  const normal = () => (dark() ? "text-sm text-slate-300" : "text-sm text-slate-700");

  return (
    <View class="flex-row overflow-hidden" style={{ width: s().sidebarWidth }}>
    <View class={dark() ? "flex-1 flex-col bg-slate-900 overflow-hidden" : "flex-1 flex-col bg-slate-50 overflow-hidden"}>
      <View class="h-[32] shrink-0 flex-row">
        <TabButton label={tr("目次", "Contents")} dark={dark()} active={s().tab !== "files"} onPress={() => props.send({ type: "tab", value: "toc" })} />
        <TabButton label={tr("ファイル", "Files")} dark={dark()} active={s().tab === "files"} onPress={() => props.send({ type: "tab", value: "files" })} />
      </View>
      <Show when={s().tab !== "files"}>
        <ListPane count={() => s().toc.length} top={listTop} height={tocH} width={() => s().sidebarWidth}
                  follow={() => s().current}>
          <For each={s().toc}>
            {(it, i) => (
              <View
                class={rowClass(i() === s().current, dark())}
                style={{ paddingL: 10 + (Math.max(1, it.l) - 1) * 14 }}
                focusable
                onPress={() => props.send({ type: "toc", index: i() })}
              >
                <Text class={it.l <= 1 ? strong() : normal()}>{it.t}</Text>
              </View>
            )}
          </For>
        </ListPane>
      </Show>
      <Show when={s().tab === "files"}>
        <View class="h-[34] shrink-0 flex-row items-center gap-2 px-2">
          <View class="flex-1 min-w-0 overflow-hidden">
            <Text class={strong()}>{s().folder !== "" ? s().folder : tr("最近使ったもの", "Recent files")}</Text>
          </View>
          <SmallButton label={tr("フォルダを開く", "Open folder")} dark={dark()} onPress={() => props.send({ type: "openFolder" })} />
        </View>
        <Show when={s().folder !== ""}>
          <ListPane count={() => s().files.length} top={filesTop} height={filesH} width={() => s().sidebarWidth}
                    follow={curFile}>
            <For each={s().files}>
              {(f, i) => (
                <View
                  class={rowClass(!!f.cur, dark())}
                  style={{ paddingL: 8 + f.d * 14 }}
                  focusable
                  onPress={() => props.send({ type: "file", index: i() })}
                >
                  <Text class={f.dir ? strong() : normal()}>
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
                  class={dark()
                    ? "h-[52] shrink-0 flex-col justify-center px-2 overflow-hidden focus:bg-slate-700 active:bg-sky-900"
                    : "h-[52] shrink-0 flex-col justify-center px-2 overflow-hidden focus:bg-slate-200 active:bg-sky-200"}
                  focusable
                  onPress={() => props.send({ type: "recent", index: i() })}
                >
                  <Text class={dark() ? "text-sm text-slate-100" : "text-sm text-slate-900"}>{r.n}</Text>
                  <Text class="text-xs text-slate-500">{r.p}</Text>
                </View>
              )}
            </For>
          </ListPane>
        </Show>
      </Show>
    </View>
    {/* 本文との境（border-r は PocketJS に無いので 1px の箱） */}
    <View class={dark() ? "w-[1] bg-slate-700" : "w-[1] bg-slate-300"} />
    </View>
  );
}

// 設定の 1 項目: 見出しと、選ぶボタンの列
function Choice(props: {
  label: string;
  options: { label: string; value: string | number }[];
  value: string | number;
  onPick: (v: string | number) => void;
}) {
  return (
    <View class="flex-col gap-1">
      <Text class="text-sm text-slate-600">{props.label}</Text>
      <View class="flex-row gap-1">
        <For each={props.options}>
          {(o) => (
            <View
              class={o.value === props.value
                ? "h-[30] px-3 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500"
                : "h-[30] px-3 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"}
              focusable
              onPress={() => props.onPick(o.value)}
            >
              <Text class={o.value === props.value ? "text-sm text-white" : "text-sm text-slate-800"}>{o.label}</Text>
            </View>
          )}
        </For>
      </View>
    </View>
  );
}

const PANEL_W = 600;
const PANEL_H = 670;
const TEXT_H = 210;   // .txt を開いているときに足す項目の高さ

function SettingsDialog(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const set = (key: string) => (value: string | number) => props.send({ type: "set", key, value });
  const doc = () => tr("文書のまま", "Document");
  // 窓が低ければダイアログを窓に収め、中身をホイールでスクロールする
  const fullH = () => PANEL_H + (s().text ? TEXT_H : 0);
  const panelH = () => Math.min(fullH(), s().height - 16);
  const [scroll, setScroll] = createSignal(0);
  const maxScroll = () => Math.max(0, fullH() - panelH());
  onScroll((e) => {
    if (!s().settingsOpen) return false;
    setScroll(Math.min(Math.max(0, scroll() + e.dy), maxScroll()));
    return true;
  });
  createEffect(() => setScroll(Math.min(scroll(), maxScroll())));
  return (
    <View class="absolute left-0 top-0" style={{ width: s().width, height: s().height }}>
      {/* 外を押すと閉じる */}
      <View
        class="absolute left-0 top-0 bg-slate-900"
        style={{ width: s().width, height: s().height, opacity: 0.35 }}
        onPress={() => props.send({ type: "settings", open: false })}
      />
      <View
        class="absolute flex-col rounded-lg bg-white overflow-hidden"
        style={{
          width: Math.min(PANEL_W, s().width - 16), height: panelH(),
          insetL: Math.max(8, (s().width - PANEL_W) / 2), insetT: Math.max(8, (s().height - panelH()) / 2),
        }}
      >
      <View class="flex-col gap-3 p-5" style={{ marginT: -scroll() }}>
        <View class="flex-row items-center">
          <Text class="text-lg text-slate-900 font-bold">{tr("設定", "Settings")}</Text>
          <View class="flex-1" />
          <View
            class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700 focus:bg-slate-600 active:bg-sky-700"
            focusable
            onPress={() => props.send({ type: "settings", open: false })}
          >
            <Text class="text-sm text-white">{tr("閉じる", "Close")}</Text>
          </View>
        </View>
        <Show when={s().text}>
          <Choice label={tr("テキストの読み方（.txt）", "Text files (.txt)")} value={s().settings.textFormat} onPick={set("textFormat")}
                  options={[{ label: tr("ルビ・傍点などを読む", "Read ruby and marks"), value: "text" },
                            { label: tr("プレーンテキスト", "Plain text"), value: "plain" }]} />
          <Choice label={tr("テキストの書字方向（.txt）", "Text direction (.txt)")} value={s().settings.textWriting} onPick={set("textWriting")}
                  options={[{ label: tr("縦書き（ページ）", "Vertical (pages)"), value: "vertical" },
                            { label: tr("横書き", "Horizontal"), value: "horizontal" }]} />
          <Choice label={tr("この文書の文字コード", "Encoding of this file") + (s().encoding ? ` — ${s().encoding}` : "")}
                  value={s().textEncoding} onPick={set("textEncoding")}
                  options={[{ label: tr("自動", "Auto"), value: "auto" }, { label: "UTF-8", value: "utf-8" },
                            { label: "Shift_JIS", value: "shift_jis" }, { label: "UTF-16 LE", value: "utf-16le" },
                            { label: "UTF-16 BE", value: "utf-16be" }]} />
        </Show>
        <Choice label={tr("表示", "View")} value={s().settings.view} onPick={set("view")}
                options={[{ label: tr("連続（窓の幅で組む）", "Scroll (fit to window)"), value: "scroll" },
                          { label: tr("ページ", "Pages"), value: "page" }]} />
        <Choice label={tr("書字方向（ページ表示）", "Writing direction (pages)")} value={s().settings.writing} onPick={set("writing")}
                options={[{ label: doc(), value: "auto" }, { label: tr("横書き", "Horizontal"), value: "horizontal" },
                          { label: tr("縦書き", "Vertical"), value: "vertical" }]} />
        <Choice label={tr("判型（ページ表示）", "Paper size (pages)")} value={s().settings.paper} onPick={set("paper")}
                options={[{ label: doc(), value: "auto" }, { label: "A4", value: "A4" }, { label: "A5", value: "A5" },
                          { label: "B6", value: "B6" }, { label: tr("文庫", "Bunko"), value: "文庫" }]} />
        <Choice label={tr("ページの並べ方（縦置きの判型）", "Page layout (portrait paper)")}
                value={!s().settings.spread ? "single" : s().settings.spreadCover ? "cover" : "pair"} onPick={set("spread")}
                options={[{ label: tr("1 ページ", "Single"), value: "single" },
                          { label: tr("見開き（1 ページ目は単独）", "Spread (cover page)"), value: "cover" },
                          { label: tr("見開き（1 ページ目から）", "Spread (from page 1)"), value: "pair" }]} />
        <Choice label={tr("言語", "Language")} value={s().settings.lang} onPick={set("lang")}
                options={[{ label: tr("自動", "Auto"), value: "auto" }, { label: "日本語", value: "ja" }, { label: "English", value: "en" }]} />
        <Choice label={tr("配色", "Theme")} value={s().settings.theme} onPick={set("theme")}
                options={[{ label: tr("明るい", "Light"), value: "light" }, { label: tr("セピア", "Sepia"), value: "sepia" },
                          { label: tr("暗い", "Dark"), value: "dark" }]} />
        <Choice label={tr("文字の大きさ（pt）", "Text size (pt)")} value={s().settings.size} onPick={set("size")}
                options={[{ label: doc(), value: 0 }, { label: "9", value: 9 }, { label: "10.5", value: 10.5 },
                          { label: "12", value: 12 }, { label: "14", value: 14 }, { label: "16", value: 16 }]} />
        <Choice label={tr("行の高さ", "Line spacing")} value={s().settings.lineHeight} onPick={set("lineHeight")}
                options={[{ label: doc(), value: 0 }, { label: "1.5", value: 1.5 }, { label: "1.75", value: 1.75 },
                          { label: "2.0", value: 2 }]} />
        <Choice label={tr("本文の書体", "Body font")} value={s().settings.font} onPick={set("font")}
                options={[{ label: doc(), value: "auto" }, { label: tr("明朝", "Serif"), value: "serif" },
                          { label: tr("ゴシック", "Sans"), value: "sans" }]} />
        <Text class="text-xs text-slate-500">{tr("Ctrl+, で開閉、Esc で閉じる", "Ctrl+, to toggle, Esc to close")}</Text>
      </View>
      </View>
    </View>
  );
}

// 検索欄（アプリの findRect と同じ大きさ）
const FIND_W = 400, FIND_H = 40, FIND_ROW_H = 44, FIND_ROWS = 7, FIND_MARGIN = 8;

function IconButton(props: { label: string; active?: boolean; onPress: () => void }) {
  return (
    <View
      class={props.active
        ? "h-[28] min-w-[28] px-2 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500"
        : "h-[28] min-w-[28] px-2 shrink-0 rounded-md items-center justify-center bg-slate-600 focus:bg-slate-500 active:bg-sky-700"}
      focusable
      onPress={props.onPress}
    >
      <Text class="text-sm text-white">{props.label}</Text>
    </View>
  );
}

function FindBox(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const f = () => s().find;
  const w = () => Math.min(FIND_W, s().width - 2 * FIND_MARGIN);
  const rows = () => Math.min(f().items.length, FIND_ROWS);
  const listH = () => (f().list && f().items.length > 0 ? rows() * FIND_ROW_H + 8 : 0);
  const listTop = () => s().top + FIND_MARGIN + FIND_H;
  const count = () => (f().query === "" ? "" : f().count === 0 ? tr("なし", "None") : (f().current + 1) + " / " + f().count);
  return (
    <View
      class="absolute flex-col rounded-lg bg-slate-700 overflow-hidden"
      style={{ width: w(), height: FIND_H + listH(), insetL: s().width - FIND_MARGIN - w(), insetT: s().top + FIND_MARGIN }}
    >
      <View class="h-[40] shrink-0 flex-row items-center gap-1 px-2">
        {/* 入力欄（文字・変換中の文字・カーソルはアプリが送る） */}
        <View class="flex-1 min-w-0 h-[28] flex-row items-center px-2 rounded-md bg-white overflow-hidden"
              focusable onPress={() => props.send({ type: "find", open: true })}>
          <Show when={f().query === "" && f().preedit === ""}>
            <Text class="text-sm text-slate-400">{tr("検索", "Find")}</Text>
          </Show>
          <Text class="text-sm text-slate-900">{f().query}</Text>
          <Text class="text-sm text-sky-700 font-bold">{f().preedit}</Text>
          <Text class="text-sm text-sky-600">▏</Text>
        </View>
        <View class="w-[56] shrink-0 items-center justify-center">
          <Text class="text-xs text-slate-200">{count()}</Text>
        </View>
        <IconButton label="↑" onPress={() => props.send({ type: "findStep", back: true })} />
        <IconButton label="↓" onPress={() => props.send({ type: "findStep", back: false })} />
        <IconButton label="Aa" active={!f().ignoreCase} onPress={() => props.send({ type: "findCase" })} />
        <IconButton label={tr("一覧", "List")} active={f().list} onPress={() => props.send({ type: "findList" })} />
        <IconButton label="×" onPress={() => props.send({ type: "find", open: false, clear: true })} />
      </View>
      <Show when={listH() > 0}>
        <ListPane count={() => f().items.length} top={listTop} height={() => rows() * FIND_ROW_H} itemH={FIND_ROW_H}
                  width={() => s().width} follow={() => f().current} left={() => s().width - FIND_MARGIN - w()}>
          <For each={f().items}>
            {(it, i) => (
              <View
                class={i() === f().current
                  ? "h-[44] shrink-0 flex-row items-center px-3 overflow-hidden bg-sky-800 focus:bg-sky-700"
                  : "h-[44] shrink-0 flex-row items-center px-3 overflow-hidden focus:bg-slate-600 active:bg-sky-800"}
                focusable
                onPress={() => props.send({ type: "findHit", index: i() })}
              >
                <Text class="text-sm text-slate-300">{it.pre}</Text>
                <Text class="text-sm text-yellow-300 font-bold">{it.hit}</Text>
                <Text class="text-sm text-slate-300">{it.post}</Text>
              </View>
            )}
          </For>
        </ListPane>
      </Show>
    </View>
  );
}

/// 上の帯のボタン 1 つ（active は入っている切り替え）
type BarEntry = { key: string; label: string; active?: boolean; onPress: () => void };

const BAR_GAP = 8, TITLE_MIN = 80, MENU_W = 160, MENU_MARGIN = 8;

/// ボタンの幅の見積もり（text-sm: 全角 14px・半角 7.5px と左右の余白 24px）。帯に入るかの判定だけに使う
function buttonWidth(label: string): number {
  let w = 0;
  for (const ch of label) w += (ch.codePointAt(0) ?? 0) < 0x2000 ? 7.5 : 14;
  return Math.ceil(w) + 24;
}

function BarItem(props: { it: BarEntry; wide?: boolean }) {
  // クラスはリテラルで書く（UI のコンパイラは文字列リテラルからクラスを拾うので、つなげた文字列は効かない）
  const cls = () =>
    props.wide
      ? props.it.active
        ? "h-[28] px-3 rounded-md items-center justify-start bg-sky-600 focus:bg-sky-500 active:bg-sky-700"
        : "h-[28] px-3 rounded-md items-center justify-start bg-slate-700 focus:bg-slate-600 active:bg-sky-700"
      : props.it.active
        ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500 active:bg-sky-700"
        : "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700 focus:bg-slate-600 active:bg-sky-700";
  return (
    <View class={cls()} focusable onPress={props.it.onPress}>
      <Text class="text-sm text-white">{props.it.label}</Text>
    </View>
  );
}

function App() {
  const [s, setS] = createSignal<State>(initial);
  const overlay = connectOverlay<State, Command>((v) => {
    setLang(v.lang === "en" ? "en" : "ja");
    setModal(!!v.settingsOpen);
    setS({ ...initial, ...v });
  });
  const send = (c: Command) => overlay.send(c);

  // 上の帯の並べ方: 入るものから優先度の順に帯に置き、入らないものは「⋯」のメニューへ
  const [menuOpen, setMenuOpen] = createSignal(false);
  const bar = () => {
    const v = s();
    const all: (BarEntry & { side: "left" | "right"; prio: number })[] = [];
    all.push({ side: "left", prio: 6, key: "reload", label: tr("読み直す", "Reload"), onPress: () => send({ type: "reload" }) });
    if (v.canBack) all.push({ side: "left", prio: 1, key: "back", label: tr("← 戻る", "← Back"), onPress: () => send({ type: "back" }) });
    if (v.canForward) all.push({ side: "left", prio: 2, key: "forward", label: tr("進む →", "Forward →"), onPress: () => send({ type: "forward" }) });
    // .txt の縦書きはいつもページで組むので、表示の切り替えは出さない
    const textVertical = v.text && v.settings.textWriting === "vertical";
    if (!textVertical) all.push({ side: "right", prio: 4, key: "view", label: v.paged ? tr("連続", "Scroll") : tr("ページ", "Pages"), onPress: () => send({ type: "view" }) });
    if (v.text) {
      all.push({ side: "right", prio: 8, key: "textWriting", label: textVertical ? tr("横書き", "Horizontal") : tr("縦書き", "Vertical"),
                 onPress: () => send({ type: "set", key: "textWriting", value: textVertical ? "horizontal" : "vertical" }) });
      all.push({ side: "right", prio: 9, key: "textFormat", label: tr("プレーン", "Plain"), active: v.settings.textFormat === "plain",
                 onPress: () => send({ type: "set", key: "textFormat", value: v.settings.textFormat === "plain" ? "text" : "plain" }) });
    }
    if (v.paged) all.push({ side: "right", prio: 5, key: "spread", label: tr("見開き", "Spread"), active: v.spread, onPress: () => send({ type: "spread" }) });
    else all.push({ side: "right", prio: 5, key: "reflow", label: tr("リフロー", "Reflow"), active: v.reflow, onPress: () => send({ type: "reflow" }) });
    all.push({ side: "right", prio: 3, key: "find", label: tr("検索", "Find"), onPress: () => send({ type: "find", open: !v.find.open, clear: false }) });
    all.push({ side: "right", prio: 7, key: "pdf", label: "PDF", onPress: () => send({ type: "exportPdf" }) });
    all.push({ side: "right", prio: 0, key: "settings", label: tr("設定", "Settings"), onPress: () => send({ type: "settings" }) });
    // 必ず置くもの（☰・開く・拡大の 3 つ）と題名の最小幅を除いた残りに、優先度の順で入れる
    const fixed = 16 + buttonWidth("☰") + buttonWidth(tr("開く", "Open")) + buttonWidth("−") + 56 + buttonWidth("＋") + 5 * BAR_GAP + TITLE_MIN;
    const more = buttonWidth("⋯") + BAR_GAP;
    const order = [...all].sort((a, b) => a.prio - b.prio);
    const total = order.reduce((w, it) => w + buttonWidth(it.label) + BAR_GAP, 0);
    let room = v.width - fixed - (fixed + total > v.width ? more : 0);
    const shown = new Set<string>();
    for (const it of order) {
      const w = buttonWidth(it.label) + BAR_GAP;
      if (w > room) break;
      room -= w;
      shown.add(it.key);
    }
    return {
      left: all.filter((it) => it.side === "left" && shown.has(it.key)),
      right: all.filter((it) => it.side === "right" && shown.has(it.key)),
      menu: all.filter((it) => !shown.has(it.key)),
    };
  };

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
      {/* 上の帯。幅が足りなければ優先度の低いボタンから「⋯」のメニューへ移す（右端が切れないように） */}
      <View class="flex-row items-center gap-2 px-2 bg-slate-800" style={{ height: s().top }}>
        <Button label="☰" onPress={() => send({ type: "sidebar" })} />
        <Button label={tr("開く", "Open")} onPress={() => send({ type: "open" })} />
        <For each={bar().left}>{(it) => <BarItem it={it} />}</For>
        <View class="flex-1 min-w-0 items-center justify-center overflow-hidden">
          <Text class="text-base text-white font-bold">{s().title}</Text>
        </View>
        <Button label="−" onPress={() => send({ type: "zoom", step: -1 })} />
        {/* 拡大率（押すと 100% に戻す） */}
        <View class="w-[56] h-[28] shrink-0 rounded-md items-center justify-center focus:bg-slate-700 active:bg-sky-700"
              focusable onPress={() => send({ type: "zoom", step: 0 })}>
          <Text class="text-sm text-slate-200">{s().zoom}%</Text>
        </View>
        <Button label="＋" onPress={() => send({ type: "zoom", step: 1 })} />
        <For each={bar().right}>{(it) => <BarItem it={it} />}</For>
        <Show when={bar().menu.length > 0}>
          <BarItem it={{ key: "more", label: "⋯", active: menuOpen(), onPress: () => setMenuOpen(!menuOpen()) }} />
        </Show>
      </View>
      {/* 目次と本文（本文はアプリが描く。当たりを取らないように何も置かない） */}
      <View class="flex-1 flex-row overflow-hidden">
        <Show when={s().sidebar}>
          <Sidebar s={s} send={send} />
        </Show>
        <View class="flex-1" />
      </View>
      {/* 下の帯 */}
      <View class={s().theme === "dark" ? "flex-row items-center gap-3 px-3 bg-slate-800" : "flex-row items-center gap-3 px-3 bg-slate-200"}
            style={{ height: s().bottom }}>
        <Text class={s().theme === "dark" ? "text-xs text-slate-300" : "text-xs text-slate-700"}>{s().progress}%</Text>
        <Text class={s().theme === "dark" ? "text-xs text-slate-300" : "text-xs text-slate-700"}>
          {s().paged ? tr("ページ ", "Page ") + s().page + (s().pageLast > s().page ? "–" + s().pageLast : "") + " / " + s().pages
                     : s().reflow ? tr("リフロー", "Reflow") : tr("固定幅", "Fixed width")}
        </Text>
        <View class="flex-1" />
        <Text class={s().theme === "dark" ? "text-xs text-slate-400" : "text-xs text-slate-600"}>{s().status}</Text>
      </View>
      <Show when={menuOpen() && bar().menu.length > 0}>
        <View class="absolute flex-col gap-1 p-2 rounded-lg bg-slate-700"
              style={{ insetL: s().width - MENU_MARGIN - MENU_W, insetT: s().top + MENU_MARGIN, width: MENU_W }}>
          <For each={bar().menu}>
            {(it) => <BarItem it={{ ...it, onPress: () => { setMenuOpen(false); it.onPress(); } }} wide />}
          </For>
        </View>
      </Show>
      <Show when={s().find.open}>
        <FindBox s={s} send={send} />
      </Show>
      <Show when={s().settingsOpen}>
        <SettingsDialog s={s} send={send} />
      </Show>
    </View>
  );
}

mount(() => <App />);
