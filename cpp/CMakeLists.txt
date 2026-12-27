cmake_minimum_required(VERSION 3.22)
project(BZ16Engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 実行時ライブラリを静的に入れる (Visual C++ 再頒布可能パッケージなしで動くように)
if (NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if (MSVC)
    add_compile_options(/utf-8 /W3 /O2 /arch:AVX2)
endif()

add_executable(refcheck tools/refcheck.cpp)
add_executable(bench tools/bench.cpp)
add_executable(render tools/render.cpp)

# 有限要素法を使うツール: Eigen (MPL2 の部分のみ)、Spectra (MPL2)、CDT (MPL2)
set(BZ16_EXTERNAL ${CMAKE_CURRENT_SOURCE_DIR}/../external)
function(bz16_fem_tool name)
    add_executable(${name} tools/${name}.cpp)
    target_include_directories(${name} PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
    target_compile_definitions(${name} PRIVATE EIGEN_MPL2_ONLY)
    if (MSVC)
        target_compile_options(${name} PRIVATE /bigobj)
    endif()
endfunction()

# 有限要素法と Python の表の照合 (ステップ5-1)
bz16_fem_tool(femcheck)

# 描いた形の差し替えの確認 (ステップ5-3a)
bz16_fem_tool(customrender)

# 輪郭からのメッシュ生成の確認 (ステップ5-4a): CDT (MPL2)
bz16_fem_tool(meshcheck)

# 輪郭ごとの計算の確認 (ステップ5-4b)
bz16_fem_tool(outlinecheck)

# 縁を固定した板の確認 (音量合わせ・音程・持続・描いた形)
bz16_fem_tool(edgecheck)

# 工場出荷のプリセットの確認 (試し弾きを WAV に書き出す)
bz16_fem_tool(presetcheck)

# ステレオの右チャンネル用の収音点を探す
add_executable(pickupsearch tools/pickupsearch.cpp)
target_include_directories(pickupsearch PRIVATE ${BZ16_EXTERNAL}/CDT/CDT/include)

# 変形量の自動化 (エンベロープ・LFO) の確認
add_executable(modcheck tools/modcheck.cpp)

# マレットの材質の試聴
add_executable(malletcheck tools/malletcheck.cpp)

# MIDI の全域 (ノート 0〜127) で鳴らしたときの確認
add_executable(rangecheck tools/rangecheck.cpp)

# 縁を固定した板の確認 (B-1)
bz16_fem_tool(clampcheck)

# 縁を固定した板の形状テーブル (B-2)
bz16_fem_tool(clamptables)

# 張った板 (ドラムヘッドの準備) の確認
bz16_fem_tool(tensioncheck)

# 空気の影響 (ドラムヘッドの Air) の確認と drum_air.bin
bz16_fem_tool(aircheck)

# ドラムヘッドの表 (張力の軸 drum.bin)
bz16_fem_tool(drumtables)

# 描いた Bar の有限要素法の確認 (bar.bin との照合・倍音の比からの削り)
add_executable(barcheck tools/barcheck.cpp)
target_include_directories(barcheck PRIVATE ${BZ16_EXTERNAL}/eigen)
target_compile_definitions(barcheck PRIVATE EIGEN_MPL2_ONLY _USE_MATH_DEFINES)

# 描いた Rod の有限要素法の確認 (丸い棒の表との照合・5 形を制御点に写す)
bz16_fem_tool(rodcheck)

# 直した不具合の再発を調べる試験 (ctest --test-dir build/tools -C Release)
bz16_fem_tool(regress)
enable_testing()
add_test(NAME regress COMMAND regress ${CMAKE_CURRENT_SOURCE_DIR}/../data)

# 工場プリセットの形を先に計算して data/shapes に書く (プラグインに埋め込む)。check で計算し直して比べる
bz16_fem_tool(shapetables)
add_test(NAME shapes COMMAND shapetables ${CMAKE_CURRENT_SOURCE_DIR}/../data ${CMAKE_CURRENT_SOURCE_DIR}/../presets/factory check)

# ゴングの 1 音の確認 (python/gong/check_cpp.py と照合・負荷)
add_executable(gongcheck tools/gongcheck.cpp)
# ゴングの音量と負荷 (Engine 経由)
add_executable(gonglevel tools/gonglevel.cpp)
# 鉄筋の束の 1 音の確認 (python/rebar/check_cpp.py と照合・負荷)
add_executable(bundlecheck tools/bundlecheck.cpp)
# 鉄筋の束の、落ち着いた形の表 (data/rebar/rest.bin) を作る
add_executable(rebarrest tools/rebarrest.cpp)
target_compile_definitions(rebarrest PRIVATE _CRT_SECURE_NO_WARNINGS)

# コイルばねの音量・負荷・照合 (python/spring/check_cpp.py)
add_executable(springcheck tools/springcheck.cpp)
