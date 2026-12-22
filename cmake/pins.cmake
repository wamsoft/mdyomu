# GitHub から取るときの依存の版（コミットに固定する）
#
# リリースを作り直しても同じものができるように、枝の名前ではなくコミットの hash で持つ。
# 隣に checkout（TYPESET_DIR など）があればそちらを使うので、開発中はこの値に縛られない。
# ただし checkout の HEAD がここと違うと、configure で警告を出す（上げ忘れの見張り）。
#
# 上げるときは make pin（tools/pin_deps.py）で書き換えてコミットする。手で書き換えない。
#   名前                  リポジトリ                   枝                     コミット
set(MDYOMU_PIN_TYPESET   "0928cf49abfcd0c6f8206a93f09abe7a5d0471b7")   # wamsoft/jtypeset  main
set(MDYOMU_PIN_GLYPHWARE "21dc2afc96cc399959b3e3bf525729a40aa92e6e")   # wamsoft/glyphware master
set(MDYOMU_PIN_KZPOCKET  "83a1b50d4be377ea75b92a4c95b6a900b7369650")   # wamsoft/kzpocket  main
set(MDYOMU_PIN_POCKETJS  "2b0c29d6f3481d48b8a2f010b870041d00f2b54c")   # wamsoft/pocketjs  krkrz-text-provider
