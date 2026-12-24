// mdyomu のまわりの UI（上の帯・左の欄（目次 / ファイル）・下の帯）。本文はアプリ（C++）が帯の間（左の欄の右）に描く。
// 状態はアプリが {"type":"state","value":State} で丸ごと送り、操作は Command を 1 行ずつ返す。
import { createSignal, createEffect, Show, For, Index } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";
import { focusNode, getFocused, pointer, hitFocusable, onScroll } from "@pocketjs/framework/input";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { type TableCommand, type TableState, type TableTheme, TableView } from "@kzpocket/ui/table-view";
import { type FieldCommand, type FieldState, TextField } from "@kzpocket/ui/text-field";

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
  pdfOpen: boolean;      // PDF の欄（左）を出している
  helpOpen: boolean;     // 使い方を出している
  pdfPanelWidth: number;
  settingsTab: string;   // 設定のタブ（view / page / text / system）
  settingsPath: string;  // 設定ファイル（空 = 保存しない）
  version: string;
  dpiLocked: boolean;    // OS の倍率の設定を起動オプションが決めている
  settings: Settings;
  find: Find;         // 検索欄（文字はアプリが受けて送ってくる）
  paged: boolean;     // ページ単位で表示している
  page: number;       // 表示しているページ（1 始まり）
  pages: number;
  pageLast: number;      // 見開きで見ている段の最後のページ
  spread: boolean;       // 見開きの設定
  spreadActive: boolean; // 見開きで並べている（縦置きの判型のときだけ）
  text: boolean;         // プレーンテキスト（.txt）を開いている
  encoding: string;      // .txt・表の文字コード（判定したもの）
  textEncoding: string;  // .txt・表の文字コードの選択（auto = 判定）
  field: FieldState;     // 入力中の文字の欄（無ければ null）
  table: TableState;     // 表（.csv / .tsv を開いているとき。無ければ null）
  tableHeader: boolean;  // 1 行目を見出しにしている
};

type FindItem = { pre: string; hit: string; post: string };   // 当たりと前後の文字
type Find = {
  open: boolean; query: string; count: number; current: number;
  list: boolean; items: FindItem[]; ignoreCase: boolean;
};

type Settings = {
  lang: string; theme: string; font: string; size: number; lineHeight: number;
  view: string; writing: string; paper: string; spread: boolean; spreadCover: boolean;
  pageWriting: string; pageFont: string; pageSize: number; pageLineHeight: number;
  margin: number; columns: number; header: string; folio: string;
  textFormat: string; textWriting: string;
  autoEnglish: boolean; verticalQuotes: boolean; tcyDigits: number; uprightCapitals: number;
  dpiScale: boolean;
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
  | { type: "settingsTab"; tab: string }
  | { type: "pdf"; open: boolean }
  | { type: "pdfSave" }
  | { type: "help"; open: boolean }
  | { type: "view" }
  | { type: "exportPdf" }
  | { type: "spread" }
  | { type: "find"; open: boolean; clear?: boolean }
  | { type: "findStep"; back: boolean }
  | { type: "findHit"; index: number }
  | { type: "findList" }
  | { type: "findCase" }
  | FieldCommand
  | TableCommand
  | { type: "tableClear" }
  | { type: "tableHeader" }
  | { type: "set"; key: string; value: string | number | boolean };

const initial: State = {
  width: 1280, height: 800, top: 40, bottom: 26,
  title: "", zoom: 100, reflow: false, canBack: false, canForward: false,
  sidebar: true, sidebarWidth: 260, toc: [], current: -1, tab: "toc", folder: "", files: [], recent: [],
  progress: 0, status: "", lang: "ja", theme: "light", settingsOpen: false, pdfOpen: false, helpOpen: false, pdfPanelWidth: 360,
  settingsTab: "view", settingsPath: "", version: "", dpiLocked: false,
  settings: { lang: "auto", theme: "light", font: "auto", size: 0, lineHeight: 0, view: "scroll", writing: "auto", paper: "auto", spread: false, spreadCover: true,
              pageWriting: "auto", pageFont: "auto", pageSize: 0, pageLineHeight: 0,
              margin: 0, columns: 0, header: "auto", folio: "auto",
              textFormat: "text", textWriting: "vertical",
              autoEnglish: true, verticalQuotes: true, tcyDigits: 2, uprightCapitals: 0, dpiScale: true },
  find: { open: false, query: "", count: 0, current: -1, list: false, items: [], ignoreCase: true },
  paged: false, page: 0, pages: 0, pageLast: 0, spread: false, spreadActive: false,
  text: false, encoding: "", textEncoding: "auto", field: null, table: null, tableHeader: true,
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

// アプリから届く状態（s()）で作る一覧は For でなく Index で並べる。状態は届くたびに新しい配列になるので、
// For だと行が作り直され、押している途中に届くと onPress が呼ばれない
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
          <Index each={s().toc}>
            {(it, i) => (
              <View
                class={rowClass(i === s().current, dark())}
                style={{ paddingL: 10 + (Math.max(1, it().l) - 1) * 14 }}
                focusable
                onPress={() => props.send({ type: "toc", index: i })}
              >
                <Text class={it().l <= 1 ? strong() : normal()}>{it().t}</Text>
              </View>
            )}
          </Index>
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
            <Index each={s().files}>
              {(f, i) => (
                <View
                  class={rowClass(!!f().cur, dark())}
                  style={{ paddingL: 8 + f().d * 14 }}
                  focusable
                  onPress={() => props.send({ type: "file", index: i })}
                >
                  <Text class={f().dir ? strong() : normal()}>
                    {f().dir ? (f().open ? "▾ " : "▸ ") + f().n : f().n}
                  </Text>
                </View>
              )}
            </Index>
          </ListPane>
        </Show>
        <Show when={s().folder === ""}>
          <ListPane count={() => s().recent.length * 2} top={filesTop} height={filesH} width={() => s().sidebarWidth}>
            <Index each={s().recent}>
              {(r, i) => (
                <View
                  class={dark()
                    ? "h-[52] shrink-0 flex-col justify-center px-2 overflow-hidden focus:bg-slate-700 active:bg-sky-900"
                    : "h-[52] shrink-0 flex-col justify-center px-2 overflow-hidden focus:bg-slate-200 active:bg-sky-200"}
                  focusable
                  onPress={() => props.send({ type: "recent", index: i })}
                >
                  <Text class={dark() ? "text-sm text-slate-100" : "text-sm text-slate-900"}>{r().n}</Text>
                  <Text class="text-xs text-slate-500">{r().p}</Text>
                </View>
              )}
            </Index>
          </ListPane>
        </Show>
      </Show>
    </View>
    {/* 本文との境（border-r は PocketJS に無いので 1px の箱） */}
    <View class={dark() ? "w-[1] bg-slate-700" : "w-[1] bg-slate-300"} />
    </View>
  );
}

// ---- 設定（kakupad の設定と同じ作り: タブ・見出し・1 行 1 項目） ----

/** 設定の 1 項目: 名前と説明、右に操作。stack なら操作を名前の下に置く（選ぶものが多いとき） */
function Row(props: { label: string; note?: string; stack?: boolean; children: any }) {
  return (
    <View class={props.stack ? "flex-col gap-1 min-h-[36]" : "flex-row items-center gap-3 min-h-[36]"}>
      <View class={props.stack ? "flex-col" : "flex-1 flex-col"}>
        <Text class="text-sm text-slate-800">{props.label}</Text>
        <Show when={props.note}>
          <Text class="text-xs text-slate-500">{props.note}</Text>
        </Show>
      </View>
      {props.children}
    </View>
  );
}

/** いくつかの値から 1 つ選ぶ */
function Choice<T>(props: { options: { label: string; value: T }[]; value: T; enabled?: boolean; onPick: (v: T) => void }) {
  return (
    <View class="flex-row gap-1 shrink-0">
      <For each={props.options}>
        {(o) => (
          <View
            class={props.enabled === false
              ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-100"
              : o.value === props.value
                ? "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500"
                : "h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"}
            focusable
            onPress={() => { if (props.enabled !== false) props.onPick(o.value); }}
          >
            <Text class={props.enabled === false ? "text-sm text-slate-400"
                         : o.value === props.value ? "text-sm text-white" : "text-sm text-slate-800"}>{o.label}</Text>
          </View>
        )}
      </For>
    </View>
  );
}

/** 数を − / + で選ぶ。values の並びを 1 つずつ進む（今の値が並びに無ければ近いものから）。0 は zeroLabel で出す */
function Stepper(props: { value: number; values: number[]; zeroLabel?: string; unit?: string; decimals?: number;
                          onPick: (v: number) => void }) {
  const num = () => (props.decimals ? props.value.toFixed(props.decimals) : String(props.value));
  const text = () => (props.value === 0 && props.zeroLabel ? props.zeroLabel : num() + (props.unit ?? ""));
  const step = (d: number) => {
    const vs = props.values;
    let i = vs.findIndex((v) => v >= props.value - 1e-6);
    if (i < 0) i = vs.length - 1;
    else if (d > 0 && vs[i] > props.value + 1e-6) i -= 1;   // 並びの間にある値は、上は次の、下は前の値へ
    const j = Math.min(Math.max(0, i + d), vs.length - 1);
    if (vs[j] !== props.value) props.onPick(vs[j]);
  };
  return (
    <View class="flex-row items-center gap-1 shrink-0">
      <View class="h-[28] w-[32] rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
            focusable onPress={() => step(-1)}>
        <Text class="text-sm text-slate-800">−</Text>
      </View>
      <View class="h-[28] w-[84] items-center justify-center">
        <Text class="text-sm text-slate-900">{text()}</Text>
      </View>
      <View class="h-[28] w-[32] rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
            focusable onPress={() => step(1)}>
        <Text class="text-sm text-slate-800">+</Text>
      </View>
    </View>
  );
}

function Section(props: { title: string; first?: boolean }) {
  return <Text class={props.first ? "text-xs text-slate-500 font-bold" : "text-xs text-slate-500 font-bold mt-3"}>{props.title}</Text>;
}

/** 本文の設定（書字方向・書体・大きさ・行の高さ）。連続表示とページ表示で別のキーに書く */
function BodyRows(props: { st: Settings; set: (key: string) => (v: string | number | boolean) => void; doc: string;
                           keys: { writing: string; font: string; size: string; lineHeight: string }; writingNote?: string }) {
  const val = (k: string) => (props.st as any)[k];
  return (
    <>
      <Row label={tr("書字方向", "Writing direction")} note={props.writingNote}>
        <Choice options={[{ label: props.doc, value: "auto" }, { label: tr("横書き", "Horizontal"), value: "horizontal" },
                          { label: tr("縦書き", "Vertical"), value: "vertical" }]}
                value={val(props.keys.writing)} onPick={props.set(props.keys.writing)} />
      </Row>
      <Row label={tr("本文の書体", "Body font")}>
        <Choice options={[{ label: props.doc, value: "auto" }, { label: tr("明朝", "Serif"), value: "serif" },
                          { label: tr("ゴシック", "Sans"), value: "sans" }]}
                value={val(props.keys.font)} onPick={props.set(props.keys.font)} />
      </Row>
      <Row label={tr("文字の大きさ", "Font size")}>
        <Stepper value={val(props.keys.size)} values={[0, 8, 9, 10, 10.5, 11, 12, 13, 14, 16, 18, 20, 24]} zeroLabel={props.doc}
                 unit=" pt" onPick={props.set(props.keys.size)} />
      </Row>
      <Row label={tr("行の高さ", "Line height")} note={tr("文字の大きさに対する倍率", "Times the font size")}>
        <Stepper value={val(props.keys.lineHeight)} values={[0, 1.25, 1.5, 1.75, 2, 2.25, 2.5]} zeroLabel={props.doc} decimals={2}
                 onPick={props.set(props.keys.lineHeight)} />
      </Row>
    </>
  );
}

// ---- PDF の欄（左。ページの設定を見ながら書き出す。kakupad の PDF の画面と同じ作り） ----

function PdfPanel(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const st = () => s().settings;
  const set = (key: string) => (value: string | number | boolean) => props.send({ type: "set", key, value });
  const doc = () => tr("文書のまま", "Document");
  const autoOnOff = () => [{ label: doc(), value: "auto" }, { label: tr("する", "On"), value: "on" },
                           { label: tr("しない", "Off"), value: "off" }];
  return (
    <View class="flex-col shrink-0 bg-white px-4 pt-3 pb-3 gap-1" style={{ width: s().pdfPanelWidth }}>
      <View class="flex-row items-center">
        <Text class="text-lg text-slate-900 font-bold">{tr("PDF 書き出し", "Export PDF")}</Text>
        <View class="flex-1" />
        <View class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
              focusable onPress={() => props.send({ type: "pdf", open: false })}>
          <Text class="text-sm text-slate-800">{tr("閉じる", "Close")}</Text>
        </View>
      </View>
      <Text class="text-xs text-slate-500">{tr("「文書のまま」は front matter の指定（無ければ既定）で組みます",
                                               "\"Document\" uses the front matter (or the default)")}</Text>
      <Section title={tr("本文", "Body text")} />
      <BodyRows st={st()} set={set} doc={doc()}
                keys={{ writing: "pageWriting", font: "pageFont", size: "pageSize", lineHeight: "pageLineHeight" }} />
      <Section title={tr("版面", "Page")} />
      <Row label={tr("判型", "Paper")} stack>
        <View class="flex-col gap-1">
          <Choice options={[{ label: doc(), value: "auto" }, { label: "A4", value: "A4" }, { label: "A5", value: "A5" },
                            { label: "B5", value: "B5" }]}
                  value={st().paper} onPick={set("paper")} />
          <Choice options={[{ label: "B6", value: "B6" }, { label: tr("文庫", "Bunko"), value: "文庫" },
                            { label: tr("新書", "Shinsho"), value: "新書" }]}
                  value={st().paper} onPick={set("paper")} />
        </View>
      </Row>
      <Row label={tr("段組", "Columns")}>
        <Stepper value={st().columns} values={[0, 1, 2, 3]} zeroLabel={doc()} unit={tr(" 段", "")} onPick={set("columns")} />
      </Row>
      <Row label={tr("余白", "Margins")}>
        <Stepper value={st().margin} values={[0, 5, 8, 10, 12, 15, 18, 20, 25, 30]} zeroLabel={doc()} unit=" mm"
                 onPick={set("margin")} />
      </Row>
      <Row label={tr("柱", "Running head")}>
        <Choice options={autoOnOff()} value={st().header} onPick={set("header")} />
      </Row>
      <Row label={tr("ノンブル", "Page numbers")}>
        <Choice options={autoOnOff()} value={st().folio} onPick={set("folio")} />
      </Row>
      <View class="flex-1" />
      <Text class="text-sm text-slate-700">{s().pages + tr(" ページ", s().pages === 1 ? " page" : " pages")}</Text>
      <View class="h-[40] rounded-md items-center justify-center bg-sky-600 focus:bg-sky-500 active:bg-sky-700"
            focusable onPress={() => props.send({ type: "pdfSave" })}>
        <Text class="text-base text-white font-bold">{tr("PDF に保存…", "Save PDF…")}</Text>
      </View>
      <Text class="text-xs text-slate-500">{tr("設定は「設定」のページのタブと同じです。Esc で閉じる",
                                               "The same as the Pages tab in Settings. Esc closes")}</Text>
    </View>
  );
}

const PANEL_W = 640;
const PANEL_H = 720;
const SETTINGS_TABS = () => [{ key: "view", label: tr("表示", "View") }, { key: "page", label: tr("ページ", "Pages") },
                             { key: "text", label: tr("テキスト（.txt）", "Text (.txt)") },
                             { key: "system", label: tr("システム", "System") }];

function SettingsDialog(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const st = () => s().settings;
  const tab = () => s().settingsTab;
  const set = (key: string) => (value: string | number | boolean) => props.send({ type: "set", key, value });
  const close = () => props.send({ type: "settings", open: false });
  const doc = () => tr("文書のまま", "Document");
  const yesNo = () => [{ label: tr("する", "On"), value: true }, { label: tr("しない", "Off"), value: false }];
  const autoOnOff = () => [{ label: doc(), value: "auto" }, { label: tr("する", "On"), value: "on" },
                           { label: tr("しない", "Off"), value: "off" }];
  const off = () => tr("しない", "Off");
  // 窓が低ければダイアログを窓に収め、タブの下をホイールでスクロールする
  const panelH = () => Math.min(PANEL_H, s().height - 16);
  const [scroll, setScroll] = createSignal(0);
  const maxScroll = () => Math.max(0, PANEL_H - panelH());
  onScroll((e) => {
    if (!s().settingsOpen) return false;
    setScroll(Math.min(Math.max(0, scroll() + e.dy), maxScroll()));
    return true;
  });
  createEffect(() => setScroll(Math.min(scroll(), maxScroll())));
  createEffect(() => { tab(); setScroll(0); });
  const width = () => Math.min(PANEL_W, s().width - 16);
  return (
    <View class="absolute left-0 top-0" style={{ width: s().width, height: s().height }}>
      {/* 外を押すと閉じる */}
      <View class="absolute left-0 top-0 bg-slate-900" style={{ width: s().width, height: s().height, opacity: 0.35 }}
            focusable onPress={close} />
      <View
        class="absolute flex-col rounded-lg bg-white overflow-hidden"
        style={{
          width: width(), height: panelH(),
          insetL: Math.max(8, (s().width - PANEL_W) / 2), insetT: Math.max(8, (s().height - panelH()) / 2),
        }}
      >
        {/* 題とタブ */}
        <View class="flex-col shrink-0 px-5 pt-4 bg-slate-100">
          <View class="flex-row items-center">
            <Text class="text-lg text-slate-900 font-bold">{tr("設定", "Settings")}</Text>
            <View class="flex-1" />
            <View class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700 focus:bg-slate-600 active:bg-sky-700"
                  focusable onPress={close}>
              <Text class="text-sm text-white">{tr("閉じる", "Close")}</Text>
            </View>
          </View>
          <View class="flex-row gap-1 mt-3 pb-2">
            <For each={SETTINGS_TABS()}>
              {(t) => (
                <View
                  class={t.key === tab()
                    ? "h-[34] px-4 shrink-0 rounded-md items-center justify-center bg-white"
                    : "h-[34] px-4 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"}
                  focusable
                  onPress={() => props.send({ type: "settingsTab", tab: t.key })}
                >
                  <Text class={t.key === tab() ? "text-sm text-sky-700 font-bold" : "text-sm text-slate-600"}>{t.label}</Text>
                </View>
              )}
            </For>
          </View>
        </View>
        {/* タブの中身 */}
        <View class="flex-1 min-h-0 overflow-hidden">
          <View class="flex-col gap-2 px-5 pt-4 pb-5" style={{ width: width(), marginT: -scroll() }}>
            <Show when={tab() === "view"}>
              <Section title={tr("表示", "Display")} first />
              <Row label={tr("配色", "Theme")}>
                <Choice options={[{ label: tr("明るい", "Light"), value: "light" }, { label: tr("セピア", "Sepia"), value: "sepia" },
                                  { label: tr("暗い", "Dark"), value: "dark" }]}
                        value={st().theme} onPick={set("theme")} />
              </Row>
              <Row label={tr("表示のしかた", "Layout")} note={tr("連続は窓に合わせて組み直します。縦書きは横へ送ります",
                                                              "Scroll reflows to the window; vertical text scrolls sideways")}>
                <Choice options={[{ label: tr("連続", "Scroll"), value: "scroll" }, { label: tr("ページ", "Pages"), value: "page" }]}
                        value={st().view} onPick={set("view")} />
              </Row>
              <Section title={tr("本文（連続表示）", "Body text (scroll)")} />
              <BodyRows st={st()} set={set} doc={doc()} keys={{ writing: "writing", font: "font", size: "size", lineHeight: "lineHeight" }}
                        writingNote={tr(".txt はテキストのタブで選びます", ".txt files: see the Text tab")} />
            </Show>

            <Show when={tab() === "page"}>
              <Section title={tr("本文（ページ表示と PDF）", "Body text (pages and PDF)")} first />
              <BodyRows st={st()} set={set} doc={doc()}
                        keys={{ writing: "pageWriting", font: "pageFont", size: "pageSize", lineHeight: "pageLineHeight" }}
                        writingNote={tr(".txt はテキストのタブで選びます", ".txt files: see the Text tab")} />
              <Section title={tr("版面", "Page")} />
              <Row label={tr("判型", "Paper")} stack>
                <Choice options={[{ label: doc(), value: "auto" }, { label: "A4", value: "A4" }, { label: "A5", value: "A5" },
                                  { label: "B5", value: "B5" }, { label: "B6", value: "B6" },
                                  { label: tr("文庫", "Bunko"), value: "文庫" }, { label: tr("新書", "Shinsho"), value: "新書" }]}
                        value={st().paper} onPick={set("paper")} />
              </Row>
              <Row label={tr("段組", "Columns")}>
                <Stepper value={st().columns} values={[0, 1, 2, 3]} zeroLabel={doc()} unit={tr(" 段", "")} onPick={set("columns")} />
              </Row>
              <Row label={tr("余白", "Margins")} note={tr("四方とも同じ幅", "The same on every side")}>
                <Stepper value={st().margin} values={[0, 5, 8, 10, 12, 15, 18, 20, 25, 30]} zeroLabel={doc()} unit=" mm"
                         onPick={set("margin")} />
              </Row>
              <Row label={tr("柱（題名）", "Running head")} note={tr("題名の無い文書はファイル名", "The file name if there is no title")}>
                <Choice options={autoOnOff()} value={st().header} onPick={set("header")} />
              </Row>
              <Row label={tr("ノンブル", "Page numbers")}>
                <Choice options={autoOnOff()} value={st().folio} onPick={set("folio")} />
              </Row>
              <Section title={tr("並べ方", "Arrangement")} />
              <Row label={tr("ページの並べ方（縦置きの判型）", "Page layout (portrait paper)")} stack>
                <Choice options={[{ label: tr("1 ページ", "Single"), value: "single" },
                                  { label: tr("見開き（1 ページ目は単独）", "Spread (cover page)"), value: "cover" },
                                  { label: tr("見開き（1 ページ目から）", "Spread (from page 1)"), value: "pair" }]}
                        value={!st().spread ? "single" : st().spreadCover ? "cover" : "pair"} onPick={set("spread")} />
              </Row>
            </Show>

            <Show when={tab() === "text"}>
              <Section title={tr("読み方", "Reading")} first />
              <Row label={tr("記法", "Markup")} note={tr("ルビ・傍点・青空文庫の注記", "Ruby, emphasis marks, Aozora notes")}>
                <Choice options={[{ label: tr("読む", "Read"), value: "text" }, { label: tr("プレーン", "Plain"), value: "plain" }]}
                        value={st().textFormat} onPick={set("textFormat")} />
              </Row>
              <Row label={tr("書字方向", "Writing direction")}>
                <Choice options={[{ label: tr("縦書き", "Vertical"), value: "vertical" },
                                  { label: tr("横書き", "Horizontal"), value: "horizontal" }]}
                        value={st().textWriting} onPick={set("textWriting")} />
              </Row>
              <Row label={tr("英字を英語として組む", "Set Latin text as English")}
                   note={tr("記法で言語を指定した部分はその言語で組みます", "Text marked with a language uses that language")}>
                <Choice options={yesNo()} value={st().autoEnglish} onPick={set("autoEnglish")} />
              </Row>
              <Show when={s().text || s().table}>
                <Row label={tr("この文書の文字コード", "Encoding of this file") + (s().encoding ? ` — ${s().encoding}` : "")} stack>
                  <Choice options={[{ label: tr("自動", "Auto"), value: "auto" }, { label: "UTF-8", value: "utf-8" },
                                    { label: "Shift_JIS", value: "shift_jis" }, { label: "UTF-16 LE", value: "utf-16le" },
                                    { label: "UTF-16 BE", value: "utf-16be" }]}
                          value={s().textEncoding} onPick={set("textEncoding")} />
                </Row>
              </Show>
              <Section title={tr("縦書きの組み方", "Vertical setting")} />
              <Row label={tr("日本語の “ ” をちょんちょん括弧にする", "Set Japanese “ ” as vertical quotes")}
                   note={tr("縦書き用の引用符で組みます", "Uses the quotes made for vertical text")}>
                <Choice options={yesNo()} value={st().verticalQuotes} onPick={set("verticalQuotes")} />
              </Row>
              <Row label={tr("縦中横にする数字", "Upright digits (tate-chu-yoko)")}
                   note={tr("この桁数までの半角数字を 1 字分に収めます", "Numbers up to this many digits fit in one character")}>
                <Stepper value={st().tcyDigits} values={[0, 1, 2, 3, 4]} zeroLabel={off()} unit={tr(" 桁", " digits")}
                         onPick={set("tcyDigits")} />
              </Row>
              <Row label={tr("立てる大文字の略語", "Upright capital abbreviations")}
                   note={tr("PDF・OS のような略語を 1 字ずつ立てます", "Abbreviations like PDF or OS stand letter by letter")}>
                <Stepper value={st().uprightCapitals} values={[0, 1, 2, 3, 4, 5, 6]} zeroLabel={off()} unit={tr(" 字", " letters")}
                         onPick={set("uprightCapitals")} />
              </Row>
            </Show>

            <Show when={tab() === "system"}>
              <Section title={tr("言語と画面", "Language and display")} first />
              <Row label={tr("表示の言語", "Language")}>
                <Choice options={[{ label: tr("OS に合わせる", "System"), value: "auto" }, { label: "日本語", value: "ja" },
                                  { label: "English", value: "en" }]}
                        value={st().lang} onPick={set("lang")} />
              </Row>
              <Row label={tr("OS の拡大率に合わせる", "Follow the OS display scale")}
                   note={s().dpiLocked ? tr("起動オプションで指定されているため変えられません", "Set by a command-line option")
                                       : tr("変えると画面全体の大きさが変わります", "Changes the size of everything")}>
                <Choice options={yesNo()} value={st().dpiScale} enabled={!s().dpiLocked} onPick={set("dpiScale")} />
              </Row>
              <Section title={tr("この版", "About")} />
              <Text class="text-sm text-slate-700">{"mdyomu " + s().version}</Text>
              <Section title={tr("設定ファイル", "Settings file")} />
              <Text class="text-xs text-slate-600">{s().settingsPath || tr("（保存しない）", "(not saved)")}</Text>
              <Row label={tr("すべての設定を既定に戻す", "Reset all settings")}
                   note={tr("最近使ったものとフォルダは残します", "Recent files and the folder are kept")}>
                <View class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-200 focus:bg-slate-300 active:bg-sky-200"
                      focusable onPress={() => props.send({ type: "set", key: "reset", value: true })}>
                  <Text class="text-sm text-slate-800">{tr("既定に戻す", "Reset")}</Text>
                </View>
              </Row>
              <Text class="text-xs text-slate-500 mt-3">{tr("Ctrl+, で開閉、Esc で閉じる", "Ctrl+, opens and closes, Esc closes")}</Text>
            </Show>
          </View>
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
        <TextField name="find" value={f().query} field={s().field} send={props.send} placeholder={tr("検索", "Find")} />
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
          <Index each={f().items}>
            {(it, i) => (
              <View
                class={i === f().current
                  ? "h-[44] shrink-0 flex-row items-center px-3 overflow-hidden bg-sky-800 focus:bg-sky-700"
                  : "h-[44] shrink-0 flex-row items-center px-3 overflow-hidden focus:bg-slate-600 active:bg-sky-800"}
                focusable
                onPress={() => props.send({ type: "findHit", index: i })}
              >
                <Text class="text-sm text-slate-300">{it().pre}</Text>
                <Text class="text-sm text-yellow-300 font-bold">{it().hit}</Text>
                <Text class="text-sm text-slate-300">{it().post}</Text>
              </View>
            )}
          </Index>
        </ListPane>
      </Show>
    </View>
  );
}

// 表の上の帯の高さ（アプリの kTableBar と同じ）
const TABLE_BAR = 40;

/** 表（.csv / .tsv）: 絞り込みの帯と、その下の表 */
function TablePane(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const t = () => s().table!;
  const dark = () => s().theme === "dark";
  const weak = () => (dark() ? "text-xs text-slate-300" : "text-xs text-slate-600");
  const rows = (n: string) => tr(n + " 行", n + " rows");
  return (
    <View class="flex-1 flex-col overflow-hidden">
      <View class={dark() ? "shrink-0 flex-row items-center gap-2 px-3 bg-slate-800" : s().theme === "sepia"
                   ? "shrink-0 flex-row items-center gap-2 px-3 bg-[#f0e6cf]" : "shrink-0 flex-row items-center gap-2 px-3 bg-slate-100"}
            style={{ height: TABLE_BAR }}>
        <TextField name="filter" value={t().filter} field={s().field} send={props.send} width={Math.max(120, Math.min(240, t().w - 260))}
                   placeholder={tr("絞り込み", "Filter")} />
        <Show when={t().filter !== ""}>
          <SmallButton label={tr("消す", "Clear")} dark={dark()} onPress={() => props.send({ type: "tableClear" })} />
        </Show>
        <Text class={weak()}>{rows(t().filter !== "" ? t().shown + " / " + t().total : String(t().total))}</Text>
        <View class="flex-1" />
        <SmallButton label={s().tableHeader ? tr("1 行目: 見出し", "Row 1: header") : tr("1 行目: 中身", "Row 1: data")} dark={dark()}
                     onPress={() => props.send({ type: "tableHeader" })} />
      </View>
      <TableView table={s().table} send={props.send} theme={s().theme as TableTheme} select
                 empty={tr("中身がありません", "No rows")} noMatch={tr("当てはまる行がありません", "No matching rows")} />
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
    <View class={cls()} focusable onPress={() => props.it.onPress()}>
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
    // PDF は kakupad と同じく左に置き、左の欄でページの設定を見ながら書き出す
    if (!v.table) all.push({ side: "left", prio: 1, key: "pdf", label: "PDF", active: v.pdfOpen, onPress: () => send({ type: "pdf", open: !v.pdfOpen }) });
    if (v.canBack) all.push({ side: "left", prio: 1, key: "back", label: tr("← 戻る", "← Back"), onPress: () => send({ type: "back" }) });
    if (v.canForward) all.push({ side: "left", prio: 2, key: "forward", label: tr("進む →", "Forward →"), onPress: () => send({ type: "forward" }) });
    const textVertical = v.text && v.settings.textWriting === "vertical";
    if (!v.pdfOpen && !v.table) all.push({ side: "right", prio: 4, key: "view", label: v.paged ? tr("連続", "Scroll") : tr("ページ", "Pages"), onPress: () => send({ type: "view" }) });
    if (v.text) {
      all.push({ side: "right", prio: 8, key: "textWriting", label: textVertical ? tr("横書き", "Horizontal") : tr("縦書き", "Vertical"),
                 onPress: () => send({ type: "set", key: "textWriting", value: textVertical ? "horizontal" : "vertical" }) });
      all.push({ side: "right", prio: 9, key: "textFormat", label: tr("プレーン", "Plain"), active: v.settings.textFormat === "plain",
                 onPress: () => send({ type: "set", key: "textFormat", value: v.settings.textFormat === "plain" ? "text" : "plain" }) });
    }
    if (v.table) { /* 表には、ページもリフローも無い */ }
    else if (v.paged) all.push({ side: "right", prio: 5, key: "spread", label: tr("見開き", "Spread"), active: v.spread, onPress: () => send({ type: "spread" }) });
    else all.push({ side: "right", prio: 5, key: "reflow", label: tr("リフロー", "Reflow"), active: v.reflow, onPress: () => send({ type: "reflow" }) });
    all.push({ side: "right", prio: 3, key: "find", label: v.table ? tr("絞り込み", "Filter") : tr("検索", "Find"), onPress: () => send({ type: "find", open: !v.find.open, clear: false }) });
    all.push({ side: "right", prio: 0, key: "settings", label: tr("設定", "Settings"), onPress: () => send({ type: "settings" }) });
    all.push({ side: "right", prio: 2, key: "help", label: tr("ヘルプ", "Help"), active: v.helpOpen, onPress: () => send({ type: "help", open: !v.helpOpen }) });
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
        <Index each={bar().left}>{(it) => <BarItem it={it()} />}</Index>
        <View class="flex-1 min-w-0 items-center justify-center overflow-hidden">
          <Text class="text-base text-white font-bold">{s().title}</Text>
        </View>
        <Show when={!s().table}>
        <Button label="−" onPress={() => send({ type: "zoom", step: -1 })} />
        {/* 拡大率（押すと 100% に戻す） */}
        <View class="w-[56] h-[28] shrink-0 rounded-md items-center justify-center focus:bg-slate-700 active:bg-sky-700"
              focusable onPress={() => send({ type: "zoom", step: 0 })}>
          <Text class="text-sm text-slate-200">{s().zoom}%</Text>
        </View>
        <Button label="＋" onPress={() => send({ type: "zoom", step: 1 })} />
        </Show>
        <Index each={bar().right}>{(it) => <BarItem it={it()} />}</Index>
        <Show when={bar().menu.length > 0}>
          <BarItem it={{ key: "more", label: "⋯", active: menuOpen(), onPress: () => setMenuOpen(!menuOpen()) }} />
        </Show>
      </View>
      {/* 目次と本文（本文はアプリが描く。当たりを取らないように何も置かない） */}
      <View class="flex-1 flex-row overflow-hidden">
        <Show when={s().pdfOpen}>
          <PdfPanel s={s} send={send} />
        </Show>
        <Show when={!s().pdfOpen && s().sidebar}>
          <Sidebar s={s} send={send} />
        </Show>
        <Show when={s().table} fallback={<View class="flex-1" />}>
          <TablePane s={s} send={send} />
        </Show>
      </View>
      {/* 下の帯 */}
      <View class={s().theme === "dark" ? "flex-row items-center gap-3 px-3 bg-slate-800" : "flex-row items-center gap-3 px-3 bg-slate-200"}
            style={{ height: s().bottom }}>
        <Text class={s().theme === "dark" ? "text-xs text-slate-300" : "text-xs text-slate-700"}>{s().table ? Math.round(s().table!.progress) : s().progress}%</Text>
        <Text class={s().theme === "dark" ? "text-xs text-slate-300" : "text-xs text-slate-700"}>
          {s().table ? tr("表", "Table") : s().paged ? tr("ページ ", "Page ") + s().page + (s().pageLast > s().page ? "–" + s().pageLast : "") + " / " + s().pages
                     : s().reflow ? tr("リフロー", "Reflow") : tr("固定幅", "Fixed width")}
        </Text>
        <View class="flex-1" />
        <Text class={s().theme === "dark" ? "text-xs text-slate-400" : "text-xs text-slate-600"}>{s().status}</Text>
      </View>
      <Show when={menuOpen() && bar().menu.length > 0}>
        <View class="absolute flex-col gap-1 p-2 rounded-lg bg-slate-700"
              style={{ insetL: s().width - MENU_MARGIN - MENU_W, insetT: s().top + MENU_MARGIN, width: MENU_W }}>
          <Index each={bar().menu}>
            {(it) => <BarItem it={{ ...it(), onPress: () => { setMenuOpen(false); it().onPress(); } }} wide />}
          </Index>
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
