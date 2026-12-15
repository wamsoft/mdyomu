import { defineHostConfig } from "@pocketjs/framework/host-config";

// mdyomu のまわりの UI（上の帯・下の帯）。論理画面は契約の最大の大きさで、根の箱を窓の大きさ（state の width / height）にする
export default defineHostConfig({
  host: "../host/pocket.host.json",
  app: {
    id: "jp.wamsoft.mdyomu",
    title: "mdyomu",
    version: "0.1.0",
    entry: "main.tsx",
    output: "mdyomu",
    framework: "solid",
    viewport: { fixed: { logical: [3840, 2160], presentation: "native" } },
    features: ["text.glyphs.baked", "input.buttons", "input.pointer", "input.scroll"],
  },
});
