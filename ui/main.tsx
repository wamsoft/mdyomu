// mdyomu のまわりの UI（K0: 上の帯と下の帯）。本文はアプリ（C++）が帯の間に描く。
// 状態はアプリが {"type":"state","value":State} で丸ごと送り、操作は Command を 1 行ずつ返す。
import { createSignal, Show } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";

type State = {
  width: number;      // 窓の大きさ（UI の論理 px）
  height: number;
  top: number;        // 上の帯の高さ
  bottom: number;     // 下の帯の高さ
  title: string;      // 開いている文書の名前
  zoom: number;       // 拡大率（%）
  reflow: boolean;    // 窓の幅で組み直すか
  canBack: boolean;   // リンクで飛ぶ前の位置へ戻れるか
  progress: number;   // 読んだ位置（%）
  status: string;     // 下の帯の右（組版の時間・リンク先など）
};

type Command =
  | { type: "open" }
  | { type: "reload" }
  | { type: "back" }
  | { type: "zoom"; step: number }   // +1 / -1、0 で 100%
  | { type: "reflow" };

const initial: State = {
  width: 1280, height: 800, top: 40, bottom: 26,
  title: "", zoom: 100, reflow: false, canBack: false, progress: 0, status: "",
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

function App() {
  const [s, setS] = createSignal<State>(initial);
  const overlay = connectOverlay<State, Command>((v) => setS({ ...initial, ...v }));
  const send = (c: Command) => overlay.send(c);

  return (
    <View class="absolute left-0 top-0 flex-col" style={{ width: s().width, height: s().height }}>
      {/* 上の帯 */}
      <View class="flex-row items-center gap-2 px-2 bg-slate-800" style={{ height: s().top }}>
        <Button label="開く" onPress={() => send({ type: "open" })} />
        <Button label="読み直す" onPress={() => send({ type: "reload" })} />
        <Show when={s().canBack}>
          <Button label="← 戻る" onPress={() => send({ type: "back" })} />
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
      {/* 本文（アプリが描く。当たりを取らないように何も置かない） */}
      <View class="flex-1" />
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
