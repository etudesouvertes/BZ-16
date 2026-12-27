# Études ouvertes BZ-16

板・太鼓・棒・ゴング・ばねなどを叩いた音を、物理の計算で作る打楽器のシンセサイザーです（Windows・VST3 / Standalone・無料・オープンソース）。
A free and open-source percussion synthesizer for Windows (VST3 / Standalone) that computes the sound of struck plates, drums, bars, gongs, springs and more from physics.

**[日本語](#日本語) · [English](#english)**

<p align="center"><img src="docs/manual/images/en/main.png" width="720" alt="BZ-16"></p>

<p align="center"><a href="https://github.com/etudesouvertes/BZ-16/releases/latest"><b>ダウンロード / Download</b></a></p>

---

## 日本語

### できること
録音した音（サンプル）は使わず、物の形と材質から、どう振動するかを計算して鳴らします。

- **8 種類の鳴らす物（Body）:** 金属の板、太鼓の膜、棒（マリンバの音板のような棒と、曲げた丸い棒）、ゴング、オルゴールの櫛、鉄筋の束、コイルばね。
- **鳴らしたまま形を変える:** Morph つまみで、平らな板が曲面へ曲がり、倍音全体が形に沿って動きます。エンベロープ、LFO、ホイール、アフタータッチでも動かせます。
- **形を描く:** 板の高さと輪郭、棒の削り方や曲げ方を自分で描けます。描いた形は有限要素法で計算します。
- **5 種類のマレット**と、動かせる打点・収音点。
- 太鼓には、まわりの空気、胴、響き線、張力による音程の揺れを加えられます。
- 最大 32 ステップのアルペジエーター。
- エフェクト（ドライブ、コーラス、フランジャー、ディレイ、リバーブ）。
- プリセット 76 種類。
- 波形とスペクトルの表示（2D / 3D）、画面の鍵盤と PC キーボードでの演奏。
- 説明と案内は、日本語と英語で切り替えられます。

### 動く環境
- Windows 10 / 11（64 ビット）
- AVX2 に対応した CPU（おおよそ、Intel は 2013 年の第 4 世代 Core 以降、AMD は 2015 年以降のほとんどの CPU）
- VST3 プラグインを使える DAW（Reaper、Ableton Live、Cubase、FL Studio、Bitwig など）。DAW がなくても、Standalone 版で鳴らせます。

Mac には対応していません。

### 入れ方
1. [配布ページ](https://github.com/etudesouvertes/BZ-16/releases/latest)から `BZ-16-<版>-win64-setup.exe` を落とします。
2. DAW を閉じてから開き、画面の案内に沿って進めます。VST3 プラグインと Standalone 版の、片方だけを入れることもできます。
3. DAW を起動して、プラグインを探し直します。インストゥルメント（音源）の扱いで、「Etudes ouvertes」の「BZ-16」として表示されます。

コード署名をしていないため、「Windows によって PC が保護されました」と出ることがあります。配布ページから落としたファイルであれば、「詳細情報」→「実行」で開けます。
手で入れたい方には、zip もあります。入れ方は、中の README.txt をご覧ください。

### 使い方
同梱のマニュアル（HTML、日本語と英語）をご覧ください。インストーラーで入れたときは、スタートメニューの「Etudes ouvertes」から開けます。

### 不具合の報告と質問
[Issues](https://github.com/etudesouvertes/BZ-16/issues) にお願いします（GitHub のアカウントが要ります）。日本語でも英語でも構いません。個別のご質問への回答や、修正の時期はお約束できません。

### ソースからのビルド
[開発メモ](docs/development.md)に、ビルドの手順、音源の作り、テストをまとめています。

### ライセンス
BZ-16 は [GNU Affero General Public License v3](LICENSE)（AGPLv3）で公開しているフリーソフトウェアです。無料で使え、改変・再配布もできます。改変したものを配るときは、同じ AGPLv3 でソースも公開してください。BZ-16 で作った音やプリセットのファイルは、ご自由にお使いください。

Études ouvertes のロゴ（[Resources/Icons](Resources/Icons/README.md)）は AGPLv3 の対象外です（© 2026 Études ouvertes. All rights reserved）。改変版を配るときは、ロゴを外すか差し替えてください。

使っている部品（JUCE、VST3 SDK、Eigen、Spectra、CDT など）のライセンスは [THIRD-PARTY.txt](Packaging/THIRD-PARTY.txt) にあります。

---

## English

### What it does
BZ-16 uses no recorded samples. It computes how an object vibrates from its shape and material, and plays the result.

- **Eight things to strike or pluck:** a metal plate, a drumhead, bars (like marimba bars) and bent rods, a gong, the comb of a music box, a bundle of rebar, and a coil spring.
- **Change the shape while it rings:** the Morph knob bends a flat plate into a curved one, and all the overtones move with it. An envelope, an LFO, the mod wheel and aftertouch can move it too.
- **Draw your own shapes:** the height and outline of a plate, the undercut of a bar, or the bends of a rod. BZ-16 computes them with the finite element method.
- **Five kinds of mallet**, and strike and pickup points you can move.
- For drums: the surrounding air, the shell, snare wires, and a pitch bend from tension.
- An arpeggiator with up to 32 steps.
- Effects: drive, chorus, flanger, delay and reverb.
- 76 presets.
- Waveform and spectrum display (2D / 3D); play with the on-screen keyboard or your computer keyboard.
- Help and messages in English or Japanese.

### Requirements
- Windows 10 / 11 (64-bit)
- A CPU with AVX2 (roughly, Intel Core from the 4th generation (2013) on, and most AMD CPUs from 2015 on)
- A DAW that hosts VST3 plug-ins (Reaper, Ableton Live, Cubase, FL Studio, Bitwig, etc.). Without a DAW, you can play the Standalone version.

There is no Mac version.

### Installation
1. Download `BZ-16-<version>-win64-setup.exe` from the [releases page](https://github.com/etudesouvertes/BZ-16/releases/latest).
2. Close your DAW, open the file and follow the steps. You can install only the VST3 plug-in or only the Standalone version.
3. Start your DAW and let it rescan plug-ins. BZ-16 appears as an instrument: "BZ-16" by "Etudes ouvertes".

BZ-16 is not code-signed, so Windows may say "Windows protected your PC". If you downloaded the file from the releases page, click "More info" → "Run anyway".
If you prefer to copy the files yourself, there is also a zip. The README.txt inside explains how.

### How to use
See the included manual (HTML, English and Japanese). If you used the installer, it is in the Start menu under "Etudes ouvertes".

### Bug reports and questions
Please use [Issues](https://github.com/etudesouvertes/BZ-16/issues) (you need a GitHub account), in English or Japanese. Individual replies and the timing of fixes cannot be promised.

### Building from source
The [development notes](docs/development.md) (in Japanese) cover building, how the engine works, and the tests.

### License
BZ-16 is free software released under the [GNU Affero General Public License v3](LICENSE) (AGPLv3). You may use it free of charge, and modify and redistribute it. If you distribute a modified version, publish its source code under the same AGPLv3. Sounds and preset files you make with BZ-16 are yours to use freely.

The Études ouvertes logo ([Resources/Icons](Resources/Icons/README.md)) is not covered by the AGPLv3 (© 2026 Études ouvertes. All rights reserved). Remove or replace it if you distribute a modified version.

Licenses of the components used (JUCE, VST3 SDK, Eigen, Spectra, CDT, etc.) are in [THIRD-PARTY.txt](Packaging/THIRD-PARTY.txt).
