cmake_minimum_required(VERSION 3.22)
project(BZ16Engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC)
    add_compile_options(/utf-8 /W3 /O2 /arch:AVX2)
endif()

add_executable(refcheck tools/refcheck.cpp)
add_executable(bench tools/bench.cpp)
add_executable(render tools/render.cpp)
add_executable(bowmap tools/bowmap.cpp)

# 有限要素法 (ステップ5-1): Eigen (MPL2 の部分のみ) と Spectra
set(BZ16_EXTERNAL ${CMAKE_CURRENT_SOURCE_DIR}/../external)
add_executable(femcheck tools/femcheck.cpp)
target_include_directories(femcheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include)
target_compile_definitions(femcheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(femcheck PRIVATE /bigobj)
endif()

# 描いた形の弓の簡易な地図 (ステップ5-2)
add_executable(custombow tools/custombow.cpp)
target_include_directories(custombow PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include)
target_compile_definitions(custombow PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(custombow PRIVATE /bigobj)
endif()

# 描いた形の差し替えの確認 (ステップ5-3a)
add_executable(customrender tools/customrender.cpp)
target_include_directories(customrender PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(customrender PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(customrender PRIVATE /bigobj)
endif()

# 輪郭からのメッシュ生成の確認 (ステップ5-4a): CDT (MPL2)
add_executable(meshcheck tools/meshcheck.cpp)
target_include_directories(meshcheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(meshcheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(meshcheck PRIVATE /bigobj)
endif()

# 輪郭ごとの計算の確認 (ステップ5-4b)
add_executable(outlinecheck tools/outlinecheck.cpp)
target_include_directories(outlinecheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(outlinecheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(outlinecheck PRIVATE /bigobj)
endif()

# 工場出荷のプリセットの確認 (試し弾きを WAV に書き出す)
# 縁を固定した板の確認 (音量合わせ・音程・持続・描いた形)
add_executable(edgecheck tools/edgecheck.cpp)
target_include_directories(edgecheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(edgecheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(edgecheck PRIVATE /bigobj)
endif()

add_executable(presetcheck tools/presetcheck.cpp)
target_include_directories(presetcheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(presetcheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(presetcheck PRIVATE /bigobj)
endif()

# ステレオの右チャンネル用の収音点を探す
add_executable(pickupsearch tools/pickupsearch.cpp)
target_include_directories(pickupsearch PRIVATE ${BZ16_EXTERNAL}/CDT/CDT/include)

# 演奏中の操作 (ホイール・アフタータッチ) の確認
add_executable(exprcheck tools/exprcheck.cpp)

# 変形量の自動化 (エンベロープ・LFO) の確認
add_executable(modcheck tools/modcheck.cpp)
add_executable(fbcheck tools/fbcheck.cpp)

# マレットの材質の試聴
add_executable(malletcheck tools/malletcheck.cpp)

# 弓の位置を動かしたときに持続するかの地図
add_executable(poscheck tools/poscheck.cpp)

# MIDI の全域 (ノート 0〜127) で鳴らしたときの確認
add_executable(rangecheck tools/rangecheck.cpp)

# 縁を固定した板の確認 (B-1)
add_executable(clampcheck tools/clampcheck.cpp)
target_include_directories(clampcheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(clampcheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(clampcheck PRIVATE /bigobj)
endif()

# 縁を固定した板の形状テーブル (B-2)
add_executable(clamptables tools/clamptables.cpp)
target_include_directories(clamptables PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include)
target_compile_definitions(clamptables PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(clamptables PRIVATE /bigobj)
endif()

# 縁を固定した板の弓の位置の候補 (B-3)
add_executable(clampsearch tools/clampsearch.cpp)
target_include_directories(clampsearch PRIVATE ${BZ16_EXTERNAL}/CDT/CDT/include)

# 張った板 (ドラムヘッドの準備) の確認
add_executable(tensioncheck tools/tensioncheck.cpp)
target_include_directories(tensioncheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(tensioncheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(tensioncheck PRIVATE /bigobj)
endif()

# 空気の影響 (ドラムヘッドの Air) の確認と drum_air.bin
add_executable(aircheck tools/aircheck.cpp)
target_include_directories(aircheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(aircheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(aircheck PRIVATE /bigobj)
endif()

# ドラムヘッドの表 (張力の軸 drum.bin)
add_executable(drumtables tools/drumtables.cpp)
target_include_directories(drumtables PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(drumtables PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(drumtables PRIVATE /bigobj)
endif()

# 描いた Bar の有限要素法の確認 (bar.bin との照合・倍音の比からの削り)
add_executable(barcheck tools/barcheck.cpp)
target_include_directories(barcheck PRIVATE ${BZ16_EXTERNAL}/eigen)
target_compile_definitions(barcheck PRIVATE EIGEN_MPL2_ONLY _USE_MATH_DEFINES)

# 描いた Rod の有限要素法の確認 (丸い棒の表との照合・5 形を制御点に写す)
add_executable(rodcheck tools/rodcheck.cpp)
target_include_directories(rodcheck PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include)
target_compile_definitions(rodcheck PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(rodcheck PRIVATE /bigobj)
endif()

# 弓の倍音をモードにそろえる形を探す (2026-12-18)
add_executable(harmonicopt tools/harmonicopt.cpp)
target_include_directories(harmonicopt PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(harmonicopt PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(harmonicopt PRIVATE /bigobj)
endif()

# 直した不具合の再発を調べる試験 (ctest --test-dir build/tools -C Release)
add_executable(regress tools/regress.cpp)
target_include_directories(regress PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(regress PRIVATE EIGEN_MPL2_ONLY)
if (MSVC)
    target_compile_options(regress PRIVATE /bigobj)
endif()
# 試作: モード数を 80 に増やす (平板と Drum だけ。プラグインは 40 のまま)
add_executable(modes80 EXCLUDE_FROM_ALL tools/modes80.cpp)
target_include_directories(modes80 PRIVATE ${BZ16_EXTERNAL}/eigen ${BZ16_EXTERNAL}/spectra/include ${BZ16_EXTERNAL}/CDT/CDT/include)
target_compile_definitions(modes80 PRIVATE EIGEN_MPL2_ONLY BZ_MAX_MODES=80)
if (MSVC)
    target_compile_options(modes80 PRIVATE /bigobj)
endif()
enable_testing()
add_test(NAME regress COMMAND regress ${CMAKE_CURRENT_SOURCE_DIR}/../data)
