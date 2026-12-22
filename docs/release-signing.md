# Windows の配布物の署名（管理者向け）

mdyomu と kakupad の Windows の配布物には、GitHub Actions のリリース処理（`.github/workflows/release.yml`）が
Azure Artifact Signing（旧 Trusted Signing）で自社の署名を付けます。この文書は、その準備・リポジトリの足し方・止め方です。
使う人向けの説明は README にあります。

テナント ID・サブスクリプション ID・クライアント ID はここに書かず、GitHub の environment の secrets に置きます
（公開リポジトリの実行ログは誰でも読めるので、variables ではなく、ログで伏せ字になる secrets にします）。

## 仕組み

```
pins ─ build（未署名の中身を作る）─ sign-windows（署名して包む）─ verify-windows（入れて確かめる）─ release（下書き）
                                     └ environment: release と id-token: write はここだけ
```

- **長期の秘密情報は無い**。GitHub が実行ごとに出す短命のトークン（OIDC）を、Azure の
  ユーザー割り当てマネージド ID が受け取ります。この種の ID にはパスワードも証明書も作れません
- **ID はリポジトリごとに 1 つ**。フェデレーション資格情報の subject は、そのリポジトリの environment `release` に完全一致。
  付けるロールは証明書プロファイル 1 つに対する `Artifact Signing Certificate Profile Signer` だけです
- **誰が署名できるかは environment `release` が決める**。タグ `v*` と枝 `main` からだけ、承認者が承認したときだけ動きます。
  subject にはタグや枝の名前が入らないので、この保護を外すと、書き込み権限のある人は誰でもどの枝からでも署名できます
- 署名するのは 1 回のリリースにつき 3 つ: 本体の exe（zip とインストーラで同じもの）・アンインストーラ・インストーラ。
  Basic の枠は月 5,000 回で、アカウント内の全プロファイルの合計です
- 他社の署名が付いた exe / dll はそのまま配ります。署名の無い見知らぬ exe / dll が混ざると止まるので、自分たちのものなら
  `tools/package.py` の `OWN_BINARIES` に足します

| きっかけ | 署名 | Release |
|---|---|---|
| 本家のタグ `v*` | 必ずする。署名か検証に失敗したら Release を作らない | 下書き |
| 本家の手動実行 | `sign` を選んだときだけ | 作らない（artifact に上がる） |
| フォーク | しない（ビルドは通る） | フォークのタグなら未署名で下書き |

**残る弱点**: 署名のジョブは、build のジョブが作ったものを信じて署名します。build で動く他社の action や依存が中身を
書き換えれば、それに署名してしまいます。action はコミットに固定しているので、上げるときは変更内容を見てください。

## 準備（リポジトリごとに一度）

要るもの: 署名アカウントと証明書プロファイル（本人確認が済んでいること）、リソースグループの Owner、
リポジトリの管理者権限、`az login` と `gh auth login`。PowerShell で実行します。

```powershell
$repo    = "mdyomu"                 # 足すリポジトリの名前
$rg      = "rg-codesigning"
$account = "wamsoft"
$profileName = "wamsoft-public"
$id      = "id-sign-$repo"
```

### 1. Azure: ID を作り、GitHub の environment と結び、ロールを付ける

```powershell
az provider register --namespace Microsoft.ManagedIdentity --wait      # サブスクリプションで一度だけ
az identity create -g $rg -n $id -l japaneast

$prefix = (gh api "repos/wamsoft/$repo/actions/oidc/customization/sub" | ConvertFrom-Json).sub_claim_prefix
$prefix     # repo:wamsoft@<組織の番号>/<リポジトリ>@<リポジトリの番号> の形
az identity federated-credential create -g $rg --identity-name $id -n github-release `
  --issuer "https://token.actions.githubusercontent.com" `
  --subject "${prefix}:environment:release" --audiences "api://AzureADTokenExchange"

$principal = az identity show -g $rg -n $id --query principalId -o tsv
$rgId      = az group show -n $rg --query id -o tsv
$scope     = "$rgId/providers/Microsoft.CodeSigning/codeSigningAccounts/$account/certificateProfiles/$profileName"
az role assignment create --assignee-object-id $principal --assignee-principal-type ServicePrincipal `
  --role "Artifact Signing Certificate Profile Signer" --scope $scope
```

2026-07-15 より前に作られて名前も変えていないリポジトリは、番号の付かない古い形の subject を使うことがあります。
`sub_claim_prefix` が空なら `repo:wamsoft/<リポジトリ>` です。大文字小文字まで完全に一致しないと通りません。

### 2. GitHub: environment `release` を作って守る

```powershell
$reviewers = "wtnbgo", "yukidaore" | ForEach-Object { @{ type = "User"; id = [int](gh api "users/$_" --jq .id) } }
@{ prevent_self_review = $false; can_admins_bypass = $false; reviewers = @($reviewers)
   deployment_branch_policy = @{ protected_branches = $false; custom_branch_policies = $true } } |
  ConvertTo-Json -Depth 4 | gh api -X PUT "repos/wamsoft/$repo/environments/release" --input -
gh api -X POST "repos/wamsoft/$repo/environments/release/deployment-branch-policies" -f name="v*" -f type=tag
gh api -X POST "repos/wamsoft/$repo/environments/release/deployment-branch-policies" -f name=main -f type=branch
```

`can_admins_bypass` は、管理者が承認やタグの制限を素通りできる設定を切るものです。最初のコマンドの出力で `false` に
なっているかを見て、違えば画面（Settings → Environments → release の
Allow administrators to bypass configured protection rules）で外します。

environment は**守りを付けてから** secrets を入れます。存在しない environment を workflow が指すと、GitHub は守りの無いものを
黙って作るので、消してしまったときは作り直すまでタグを push しないでください。

```powershell
az account show --query tenantId -o tsv | gh secret set AZURE_TENANT_ID --env release -R "wamsoft/$repo"
az account show --query id -o tsv       | gh secret set AZURE_SUBSCRIPTION_ID --env release -R "wamsoft/$repo"
az identity show -g $rg -n $id --query clientId -o tsv | gh secret set AZURE_CLIENT_ID --env release -R "wamsoft/$repo"
```

### 3. 確かめる

```powershell
gh workflow run release.yml -R "wamsoft/$repo" --ref main -f sign=true
```

Actions の画面で `sign-windows` を承認します。`verify-windows` まで緑なら、発行元・タイムスタンプ・インストール・起動・
アンインストールまで通っています。ロールを付けた直後は反映に数分かかり、403 になることがあります。

## リリースのとき

タグ `v*` を push すると `sign-windows` が承認待ちで止まります。タグとコミットを確かめて承認してください。
未署名の中身は 7 日で消えるので、それより後になったら実行全体をやり直します。

失敗したときは画面の «Re-run failed jobs» でやり直せます。`verify-windows` だけの失敗なら署名は使い直しません。

| 症状 | 見るところ |
|---|---|
| `sign-windows` が始まらずに拒否される | environment の Deployment branches and tags に、そのタグ・枝が合っているか |
| `AADSTS700213` / `AADSTS7002138` など subject が合わない | フェデレーション資格情報の subject。エラーに出た実際の値と比べる（リポジトリの改名・移管で変わる） |
| 署名が 403 | ロールとその範囲、エンドポイントの地域、プロファイル名、本人確認の期限 |
| `SHA-512 が違う` | dlib のパッケージが想定と違う。中身を確かめるまでハッシュを書き換えない |

## 別のリポジトリに足す

1. 上の「準備」を `$repo` を変えて行う（ID・environment・secrets はそのリポジトリ専用になる）
2. `tools/sign_windows.py` をそのまま写し、`release.yml` の `sign-windows`・`verify-windows`・`release` の条件と、`tools/package.py` の
   `--from-stage`、`.iss` の `SignWith` を取り込む。`pins` と `release` にあるリポジトリ名（`wamsoft/<名前>`）を直す
3. `OWN_BINARIES` に自分たちの実行ファイルを並べる

`tools/sign_windows.py` は全部のリポジトリで同じ内容にします。直したらほかにも写してください。

## 止める

| したいこと | 方法 |
|---|---|
| 1 つのリポジトリの署名を止める | `az identity federated-credential delete -g $rg --identity-name $id -n github-release`。新しいログインはできなくなる |
| すぐに確実に止める | 上に加えて、ロールを外す: `az role assignment delete --assignee $principal --scope $scope` |
| やめる | `az identity delete -g $rg -n $id` と、GitHub の environment の削除（workflow も直す） |
| 不正な署名が出回った | ポータルの証明書プロファイルで、その証明書を拇印から失効させる（取り消せない。失効日時より後の署名が無効になる） |

止めている間、本家のタグは `sign-windows` で失敗し、Release は作られません（未署名のまま出さないため）。

## 道具の更新

- **dlib**: `tools/sign_windows.py` の `DLIB_VERSION` と `DLIB_SHA512`。ハッシュは NuGet の `Microsoft.ArtifactSigning.Client` の
  その版の packageHash（SHA-512、base64）
- **action**: `release.yml` の `uses:` のコミットと、後ろに書いた版
- signtool・Inno Setup・Azure CLI・.NET 8 はランナー（`windows-latest`）に入っているもの

## 手元で署名を試す

Signer ロールのある人は、`az login` とクライアントツール（`winget install -e --id Microsoft.Azure.ArtifactSigningClientTools`）が
あれば手元でも動かせます。枠を使うので、試すのは必要なときだけにします。

```powershell
$env:ARTIFACT_SIGNING_PUBLISHER = "WAMSOFT LTD. PARTNERSHIP"
$env:ARTIFACT_SIGNING_ENDPOINT  = "https://jpe.codesigning.azure.net"
$env:ARTIFACT_SIGNING_ACCOUNT   = "wamsoft"
$env:ARTIFACT_SIGNING_PROFILE   = "wamsoft-public"
python tools/sign_windows.py sign <exe>
python tools/sign_windows.py verify <exe>     # 確かめるだけなら PUBLISHER だけでよい
```
