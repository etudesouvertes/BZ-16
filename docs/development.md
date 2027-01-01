# BZ-16 の開発メモ

音源の作り、ビルド、テスト、配布物の作り方です。使い方は[マニュアル](manual/manual.ja.md)、BZ-16 の紹介は [README](../README.md) をご覧ください。

## 構成

| 場所 | 中身 |
|---|---|
| `plugin/Source` | プラグイン（JUCE）。音源の本体は `Engine.h`（JUCE に頼らない） |
| `plugin/Tests` | プラグインを DAW なしで動かす試験 |
| `cpp/src` | 1 音の計算（`ModalVoice.h` など）、有限要素法（`ShellFem.h`・`BarFem.h`・`RodFem.h`）、メッシュ |
| `cpp/tools` | 照合・試験・速度測定・表の作成のプログラム |
| `python` | 有限要素法と音作りの試作。C++ の計算の照合元で、プラグインに埋め込む表の一部もここで作る |
| `data` | プラグインに埋め込む表（モードの周波数と形、計算済みの形） |
| `presets/factory` | 工場出荷のプリセット（`python/make_factory_presets.py` が作る） |
| `external` | JUCE・Eigen・Spectra・CDT（サブモジュール） |

## 音源の中身
- **Plate・Drum・Bar・Rod：** 物の振動を 40 個（Drum は 80 個）のモードに分けて足し合わせます。モードの周波数と形は有限要素法で求めます。Morph の 11 段の表を前もって作り、鳴らしながら段の間を補間します。
  - 板は浅いシェル（Marguerre）で、面外は Morley 要素、面内は 2 次の要素です。Drum は張力をかけた板、Bar と Rod は梁です。
  - マレットの Felt・Rubber・Wood・Metal は、板とのぶつかり（Hunt–Crossley の接触）を 1 サンプルごとに解きます。
- **Gong：** 強く叩くと音が崩れる、板の非線形の振動を、500 モードと 24 点の近似で計算します（`cpp/src/GongVoice.h`）。
- **Comb：** 片端を固定した歯のモードと、箱の共鳴です（`plugin/Source/CombSection.h`）。
- **Rebar：** 鉄筋どうしがぶつかり、こすれる動きを計算します（`cpp/src/BundleVoice.h`）。
- **Spring：** 両端を固定したコイルのモードと、鉄板の響きです（`plugin/Source/SpringSection.h`）。
- 自分で描いた形は、別のスレッドで計算して差し替えます（`plugin/Source/CustomShape.h`・`BarBuilder.h`・`RodBuilder.h`）。結果は `%LOCALAPPDATA%\Etudes ouvertes\BZ-16\ShapeCache` に残します（上限 200 MB）。

減衰、マレットの硬さ、箱の響きなどは、耳で決めた値です。実物の録音とは比べていません。

## ビルド（Windows）
AVX2 のある CPU と Visual Studio 2026 が要ります。

```powershell
git submodule update --init
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --target BZ16_VST3 BZ16_Standalone
```

`cmake` が見つからないときは、スタートメニューの「Developer PowerShell for VS 2026」から実行します。

成果物は `build/BZ16_artefacts/Release/VST3/BZ-16.vst3` と `build/BZ16_artefacts/Release/Standalone/BZ-16.exe` です。
インストールするときは、管理者の PowerShell で `scripts/install_vst3.ps1` を実行します（`VST3\Etudes ouvertes` に写します）。

## テスト

`powershell -ExecutionPolicy Bypass -File scripts\test.ps1` で、下の検査（pluginval 以外）を全部ビルドして走らせます（結果は `build/test-logs`）。1 つずつ走らせるときは次のとおりです。

```powershell
# 音源（数秒）と、埋め込んだ形の計算し直し（約 1 分）
cmake -S cpp -B build/tools -G "Visual Studio 18 2026" -A x64
cmake --build build/tools --config Release --target regress shapetables
ctest --test-dir build/tools -C Release -V

# プラグイン（MIDI、状態の保存、オフラインの書き出しなど。数分）
cmake --build build --config Release --target BZ16_ProcTest
ctest --test-dir build -C Release -R proctest -V

# 音のスレッドの中でメモリを確保・解放しないこと（約 15 秒）。--load を付けると、代わりにバッファーの大きさごとの負荷を測る
cmake --build build --config Release --target BZ16_RealtimeTest
build\BZ16_RealtimeTest_artefacts\Release\BZ16_RealtimeTest.exe

# pluginval で VST3 を検査（約 1 分。初回は pluginval を落とす）
powershell -ExecutionPolicy Bypass -File scripts\validate.ps1
```

- `proctest_destroy` と `proctest_cache` は実時間も測るので、ほかの処理と同時に走らせると失敗することがあります。単独でも上限を少し超えることがあるので、`scripts\test.ps1` は環境変数 `BZ16_TEST_TIME_SCALE` で時間の上限だけを 2 倍（GitHub では 4 倍）に延ばします。
- `BZ16_RealtimeTest --digest 48000` は、全部の工場プリセットを演奏して音の指紋を出します。音を変えないはずの変更の前後で比べると、1 サンプルでも違えば分かります。
- `BZ16_RealtimeTest --load` の数字は PC の状態で大きく変わります。ほかの処理を止めて測り、変更の前後は続けて測って比べます。
- `presetcheck <data> <出力> <プリセット…>` は、プリセットを鳴らして WAV に書き出します（音を変えていないことの確認に使います）。
- 描いた形の計算の結果が変わる変更をしたら、`plugin/Source/ShapeCache.h` の `kCalcVersion` を上げ、`shapetables data presets/factory` で `data/shapes` を作り直します。

## ユーザーマニュアル
本文は [docs/manual/manual.ja.md](manual/manual.ja.md)（日本語）と [docs/manual/manual.en.md](manual/manual.en.md)（英語）です。`python tools/build_manual.py` で、図も入った 1 つの HTML を言語ごとに `build/manual` へ作ります（pandoc が必要）。
図は `BZ16_ProcTest snap <png> <ページ> <プリセットの番号> <ja|en>` で、本物の画面から作ります。

## 紹介動画
`BZ16_PromoRender` をビルドし、`python tools/make_promo.py out/promo` で作ります。録画ではなく、台本どおりに本物の音源と画面を動かします。

## 配布物
`powershell -ExecutionPolicy Bypass -File scripts\package.ps1` で、インストーラー（`dist/BZ-16-<版>-win64-setup.exe`）と zip（`dist/BZ-16-<版>-win64.zip`）を作ります。版は `CMakeLists.txt` の `project(BZ16 VERSION ...)` から取ります。pandoc と、Inno Setup 6（`winget install JRSoftware.InnoSetup`）が必要です。

- インストーラーの中身は [Packaging/BZ-16.iss](../Packaging/BZ-16.iss)、利用者向けの説明は [Packaging/README.txt](../Packaging/README.txt) です。
- Visual C++ のランタイムは中に組み込みます（別に入れなくても動きます）。
- 公開する配布物は GitHub で作ります（`.github/workflows/release.yml`）。手順と、公開の前の確認は [docs/release-checklist.md](release-checklist.md) にあります。

## ライセンス
BZ-16 は [GNU Affero General Public License v3](../LICENSE)（AGPLv3）です。Études ouvertes のロゴ（[Resources/Icons](../Resources/Icons/README.md)）は対象外です。
使っている部品のライセンスは [Packaging/THIRD-PARTY.txt](../Packaging/THIRD-PARTY.txt) にあります。部品やその版を変えたら `scripts/make_third_party.ps1` で作り直します。
