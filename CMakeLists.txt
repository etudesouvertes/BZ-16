cmake_minimum_required(VERSION 3.22)
project(BZ16 VERSION 1.0.1)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 実行時ライブラリを静的に入れる (Visual C++ 再頒布可能パッケージなしで動くように)
if (NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_subdirectory(external/JUCE)

juce_add_plugin(BZ16
    COMPANY_NAME "Etudes ouvertes" # DAW が化けないよう、アクセントなしの英字（AD-6 と同じ）
    BUNDLE_ID "com.etudesouvertes.BZ16"
    PLUGIN_MANUFACTURER_CODE Tyos # Études ouvertes の作品で共通
    PLUGIN_CODE Bz16
    FORMATS VST3 Standalone
    PRODUCT_NAME "BZ-16" # DAW では「BZ-16 (Etudes ouvertes)」と出る。正式名は「Études ouvertes BZ-16」
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icons/etudesouvertes-dark.svg"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icons/etudesouvertes-dark.svg")

# 形状テーブル（python/export_tables.py が作る data/tables）を埋め込む
juce_add_binary_data(BZ16Tables
    HEADER_NAME TablesData.h
    NAMESPACE TablesData
    SOURCES
        data/tables/tables.json
        data/tables/dome.bin
        data/tables/saddle.bin
        data/tables/gutter.bin
        data/tables/free.bin
        data/mesh/mesh.bin)
target_link_libraries(BZ16 PUBLIC BZ16Tables)
# 縁を固定した板の表（cpp/tools/clamptables）。ファイル名が同じなので別の名前空間にする。
# ドラムヘッドの表（cpp/tools/drumtables）もここに入れる
juce_add_binary_data(BZ16TablesClamped
    HEADER_NAME TablesClampedData.h
    NAMESPACE TablesClampedData
    SOURCES
        data/tables_clamped/tables.json
        data/tables_clamped/dome.bin
        data/tables_clamped/saddle.bin
        data/tables_clamped/gutter.bin
        data/tables_clamped/free.bin
        data/tables_clamped/drum.bin
        data/tables_clamped/drum_air.bin)
target_link_libraries(BZ16 PUBLIC BZ16TablesClamped)
# 棒 (Bar・Rod、python/rod/export_rod_tables.py が作る)。ファイル名が同じものがあるので名前空間を分ける
juce_add_binary_data(BZ16TablesRod
    HEADER_NAME TablesRodData.h
    NAMESPACE TablesRodData
    SOURCES
        data/tables_rod/tables.json
        data/tables_rod/bar.bin
        data/tables_rod/straight.bin
        data/tables_rod/fork.bin
        data/tables_rod/triangle.bin
        data/tables_rod/helix.bin
        data/tables_rod/wire.bin
        data/tables_rod/rod_geom.json)
target_link_libraries(BZ16 PUBLIC BZ16TablesRod)

# ゴング (丸い板のモードの表、python/gong/export_gong.py が作る)
juce_add_binary_data(BZ16Gong
    HEADER_NAME GongData.h
    NAMESPACE GongData
    SOURCES data/gong/disc.bin)
target_link_libraries(BZ16 PUBLIC BZ16Gong)

# 鉄筋の束 (python/rebar/export_rebar.py と cpp/tools/rebarrest が作る)
juce_add_binary_data(BZ16Rebar
    HEADER_NAME RebarData.h
    NAMESPACE RebarData
    SOURCES data/rebar/bundle.bin data/rebar/rest.bin)
target_link_libraries(BZ16 PUBLIC BZ16Rebar)

# コイルばね (python/spring/export_spring.py が作る)
juce_add_binary_data(BZ16Spring
    HEADER_NAME SpringData.h
    NAMESPACE SpringData
    SOURCES data/spring/coils.bin)
target_link_libraries(BZ16 PUBLIC BZ16Spring)

# 工場プリセットの形の計算結果 (cpp/tools/shapetables が作る)。プリセットを選んだときに計算を待たないため
file(GLOB BZ16_SHAPES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/shapes/*.bzshape)
juce_add_binary_data(BZ16Shapes
    HEADER_NAME ShapesData.h
    NAMESPACE ShapesData
    SOURCES ${BZ16_SHAPES})
target_link_libraries(BZ16 PUBLIC BZ16Shapes)

# About の画面のロゴ (Études ouvertes のロゴ。ライセンスの対象外、Resources/Icons/README.md)
juce_add_binary_data(BZ16Brand
    HEADER_NAME BrandData.h
    NAMESPACE BrandData
    SOURCES Resources/Icons/etudesouvertes-mark-white.svg)

# 工場出荷のプリセット (python/make_factory_presets.py が作る presets/factory/NN Category - Name.bz16、中身は JSON)
file(GLOB BZ16_FACTORY_PRESETS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/presets/factory/*.bz16)
juce_add_binary_data(BZ16Presets
    HEADER_NAME FactoryPresets.h
    NAMESPACE FactoryPresets
    SOURCES ${BZ16_FACTORY_PRESETS})
target_link_libraries(BZ16 PUBLIC BZ16Presets)

target_sources(BZ16 PRIVATE plugin/Source/PluginProcessor.cpp plugin/Source/PluginEditor.cpp plugin/Source/ShapeView.cpp plugin/Source/PositionView.cpp plugin/Source/SurfacePreview.cpp plugin/Source/Shape3DView.cpp plugin/Source/RodView.cpp plugin/Source/GongView.cpp plugin/Source/CombView.cpp plugin/Source/RebarView.cpp plugin/Source/SpringView.cpp)

# 描いた形の有限要素法 (ステップ5): Eigen (MPL2 の部分のみ)、Spectra (MPL2)、CDT (MPL2、中の predicates.h は BSD-3)
target_include_directories(BZ16 PRIVATE external/eigen external/spectra/include external/CDT/CDT/include)
target_compile_definitions(BZ16 PRIVATE EIGEN_MPL2_ONLY)

target_compile_definitions(BZ16
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_USE_FLAC=0
        JUCE_USE_OGGVORBIS=0
        JUCE_USE_OPUS=0
        JUCE_USE_MP3AUDIOFORMAT=0
        JUCE_USE_WINDOWS_MEDIA_FORMAT=0
        JUCE_USE_WEBP=0)

if(MSVC)
    target_compile_options(BZ16 PRIVATE /utf-8 /arch:AVX2 /bigobj)
endif()

# AVX2 のない CPU で落ちる前に止める。AVX2 なしで組むため、本体 (BZ16) ではなく VST3・Standalone の側に入れる
target_sources(BZ16_VST3 PRIVATE plugin/Source/CpuCheck.cpp)
target_sources(BZ16_Standalone PRIVATE plugin/Source/CpuCheck.cpp)
target_compile_definitions(BZ16_Standalone PRIVATE BZ16_CPUCHECK_DIALOG)
if(MSVC)
    set_source_files_properties(plugin/Source/CpuCheck.cpp PROPERTIES COMPILE_OPTIONS "/utf-8")
endif()

target_link_libraries(BZ16
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        BZ16Brand
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# プラグイン本体 (プロセッサー) を DAW なしで動かす試験: MIDI・状態の保存・オフラインの書き出し
# cmake --build build --config Release --target BZ16_ProcTest のあと ctest --test-dir build -C Release -R proctest -V
juce_add_console_app(BZ16_ProcTest PRODUCT_NAME "BZ16_ProcTest")
set_target_properties(BZ16_ProcTest PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(BZ16_ProcTest PRIVATE plugin/Tests/proctest.cpp)
target_include_directories(BZ16_ProcTest PRIVATE $<TARGET_PROPERTY:BZ16,INCLUDE_DIRECTORIES>)
target_compile_definitions(BZ16_ProcTest PRIVATE $<TARGET_PROPERTY:BZ16,COMPILE_DEFINITIONS>)
target_link_libraries(BZ16_ProcTest PRIVATE BZ16)
if(MSVC)
    target_compile_options(BZ16_ProcTest PRIVATE /utf-8 /arch:AVX2 /bigobj)
endif()
enable_testing()
add_test(NAME proctest_midi COMMAND BZ16_ProcTest midi)
add_test(NAME proctest_offline1 COMMAND BZ16_ProcTest offline1)
add_test(NAME proctest_offline2 COMMAND BZ16_ProcTest offline2)
add_test(NAME proctest_destroy COMMAND BZ16_ProcTest destroy)
set_tests_properties(proctest_destroy PROPERTIES RUN_SERIAL TRUE)  # 止まるまでの実時間を測るので、ほかの試験と同時に走らせない
add_test(NAME proctest_cache COMMAND BZ16_ProcTest cache)

# 音のスレッドで安心して動くかどうかの検査 (メモリの確保・解放。--load で負荷を測る)
juce_add_console_app(BZ16_RealtimeTest PRODUCT_NAME "BZ16_RealtimeTest")
set_target_properties(BZ16_RealtimeTest PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(BZ16_RealtimeTest PRIVATE plugin/Tests/realtimetest.cpp plugin/Tests/AllocationWatch.cpp)
target_include_directories(BZ16_RealtimeTest PRIVATE $<TARGET_PROPERTY:BZ16,INCLUDE_DIRECTORIES>)
target_compile_definitions(BZ16_RealtimeTest PRIVATE $<TARGET_PROPERTY:BZ16,COMPILE_DEFINITIONS>)
target_link_libraries(BZ16_RealtimeTest PRIVATE BZ16)
if(MSVC)
    target_compile_options(BZ16_RealtimeTest PRIVATE /utf-8 /arch:AVX2 /bigobj /Zi)
    target_link_options(BZ16_RealtimeTest PRIVATE /DEBUG /OPT:REF /OPT:ICF)  # 見つけた場所を関数の名前で出すため
endif()
add_test(NAME realtime COMMAND BZ16_RealtimeTest)

# 紹介動画の書き出し (台本どおりに本物の音源と画面を動かす)。tools/make_promo.py から使う
juce_add_console_app(BZ16_PromoRender PRODUCT_NAME "BZ16_PromoRender")
set_target_properties(BZ16_PromoRender PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(BZ16_PromoRender PRIVATE tools/PromoRender.cpp)
target_include_directories(BZ16_PromoRender PRIVATE $<TARGET_PROPERTY:BZ16,INCLUDE_DIRECTORIES>)
target_compile_definitions(BZ16_PromoRender PRIVATE $<TARGET_PROPERTY:BZ16,COMPILE_DEFINITIONS>)
target_link_libraries(BZ16_PromoRender PRIVATE BZ16)
if(MSVC)
    target_compile_options(BZ16_PromoRender PRIVATE /utf-8 /arch:AVX2 /bigobj)
    target_link_options(BZ16_PromoRender PRIVATE /DEBUG)  # 落ちたときに場所を出す
endif()

# エンジン単体の照合・速度測定ツール（cpp/）
add_subdirectory(cpp)
