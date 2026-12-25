cmake_minimum_required(VERSION 3.25)

project(WhynotLab VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    # Runtime estático, igual aos exemplos do Tracktion: o .exe não depende do VC++ Redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # A Tracktion e o JUCE geram unidades de compilação grandes.
    add_compile_options(/bigobj)
    # O __FILE__ (os textos de log do Tracktion, por exemplo) sai sem a pasta do repositório: o exe não guarda o
    # usuário do Windows de quem compilou (pedido do código aberto, 23/10). Sem a barra final, que escaparia aspas.
    file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" whynot_source_native)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/d1trimfile:${whynot_source_native}>")

    # (31/12) O Release também gera o PDB, ao lado do exe no build: as pilhas do vigia do autoteste e das quedas
    # (o .dmp) ganham nome de função. Sem perder otimização: o /DEBUG desliga o /OPT:REF e o /OPT:ICF se eles não
    # vierem escritos. O /Z7 põe a informação no .obj (sem um .pdb de compilação disputado pelo build paralelo). O
    # /PDBALTPATH grava no exe só o nome do PDB, não a pasta (que tem o usuário do Windows de quem compilou). O PDB
    # NÃO vai no pacote: o montar-pacote.ps1 copia só o exe e confere.
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<CONFIG:Release>,Embedded,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG:FULL>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>"
                     "$<$<CONFIG:Release>:/PDBALTPATH:%_PDB%>")
endif()

#==============================================================================
# Opções do CI (.github/workflows, docs/como-rodar.md seção 13). Todas desligadas por padrão: sem elas na linha
# de comando, o build é o mesmo de antes.
option(WHYNOT_TESTS_ONLY "Configura só os testes sem JUCE (tests/); não precisa do submódulo do Tracktion" OFF)
option(WHYNOT_WERROR "Aviso vira erro (/WX) nos fontes da WHYNOT e nos testes; o JUCE e o Tracktion ficam de fora" OFF)
option(WHYNOT_ASAN "AddressSanitizer (/fsanitize=address) em tudo o que este build compila" OFF)
option(WHYNOT_GUARD_CF "Control Flow Guard (/guard:cf) no compilador e no linker" OFF)
option(WHYNOT_TEST_HOOKS "Ganchos só da prova de queda (pausa ao gravar, confirmação pelo cliente com janela); nunca no pacote" OFF)

if(WHYNOT_ASAN)
    if(MSVC)
        if(CMAKE_BUILD_TYPE STREQUAL "Debug")
            # o Debug do CMake liga o /RTC1, que o cl recusa junto com o /fsanitize=address
            message(FATAL_ERROR "WHYNOT_ASAN: use -DCMAKE_BUILD_TYPE=Release ou RelWithDebInfo (o /RTC1 do Debug não combina com o ASan)")
        endif()

        # /Z7 e /DEBUG: o relatório do ASan sai com arquivo e linha. O runtime do ASan é uma DLL do MSVC
        # (clang_rt.asan_dynamic-x86_64.dll): rode os testes num prompt com o vcvars64, que põe a pasta dela no PATH.
        add_compile_options(/fsanitize=address /Z7)
        add_link_options(/DEBUG /INCREMENTAL:NO)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address)
    endif()
endif()

# Só o /guard:cf: o /DYNAMICBASE, o /NXCOMPAT e o /HIGHENTROPYVA o linker já liga sozinho em x64. O /Qspectre fica de
# fora: precisa das bibliotecas "Spectre-mitigated" instaladas à parte e custa CPU justo nos laços do áudio.
if(WHYNOT_GUARD_CF AND MSVC)
    add_compile_options(/guard:cf)
    add_link_options(/guard:cf)
endif()

if(WHYNOT_TESTS_ONLY)
    enable_testing()
    add_subdirectory(tests)
    return()
endif()

# Correções no Tracktion, aplicadas aqui (o submódulo fica o mesmo): ver o arquivo.
include(cmake/TracktionPatches.cmake)

# JUCE 8.0.13, na versão exata que o Tracktion Engine fixa como submódulo.
add_subdirectory(external/tracktion_engine/modules/juce EXCLUDE_FROM_ALL)
# Registra tracktion_core, tracktion_graph e tracktion_engine (aliases tracktion::).
add_subdirectory(external/tracktion_engine/modules EXCLUDE_FROM_ALL)

enable_testing()
add_subdirectory(tests)

# Plugins VST3 próprios para o autoteste (efeito, instrumento e dois quebrados de propósito).
option(WHYNOT_BUILD_TEST_PLUGINS "Compila os plugins de teste em build/test_plugins" ON)

if(WHYNOT_BUILD_TEST_PLUGINS)
    add_subdirectory(tests/plugins)
endif()

# Desligado por padrão: cada alvo JUCE recompila todos os módulos (~8 min nesta máquina).
option(WHYNOT_BUILD_SPIKES "Compila as provas de conceito em spikes/" OFF)

if(WHYNOT_BUILD_SPIKES)
    add_subdirectory(spikes/engine-render)
endif()

#==============================================================================
# SDKs de terceiros baixados à parte, em external/ e fora do git (ver docs/como-rodar.md).
# Sem eles o app compila igual, só sem MP3 ou sem ASIO.

# LAME 3.100 (LGPL): o codificador de MP3, como biblioteca estática.
set(WHYNOT_LAME_DIR "${CMAKE_SOURCE_DIR}/external/lame-3.100" CACHE PATH "Código-fonte do LAME 3.100")
set(WHYNOT_HAS_LAME OFF)

if(EXISTS "${WHYNOT_LAME_DIR}/include/lame.h")
    set(LAME_SRC "${WHYNOT_LAME_DIR}/libmp3lame")
    add_library(whynot_lame STATIC
        ${LAME_SRC}/bitstream.c ${LAME_SRC}/encoder.c ${LAME_SRC}/fft.c ${LAME_SRC}/gain_analysis.c
        ${LAME_SRC}/id3tag.c ${LAME_SRC}/lame.c ${LAME_SRC}/newmdct.c ${LAME_SRC}/psymodel.c
        ${LAME_SRC}/quantize.c ${LAME_SRC}/quantize_pvt.c ${LAME_SRC}/vector/xmm_quantize_sub.c
        ${LAME_SRC}/set_get.c ${LAME_SRC}/vbrquantize.c ${LAME_SRC}/reservoir.c ${LAME_SRC}/tables.c
        ${LAME_SRC}/takehiro.c ${LAME_SRC}/util.c ${LAME_SRC}/mpglib_interface.c ${LAME_SRC}/VbrTag.c
        ${LAME_SRC}/presets.c ${LAME_SRC}/version.c)

    if(WIN32)
        # o LAME traz a configuração do MSVC pronta (configMS.h), no lugar do config.h do autoconf
        configure_file("${WHYNOT_LAME_DIR}/configMS.h" "${CMAKE_BINARY_DIR}/lame_config/config.h" COPYONLY)
        target_compile_definitions(whynot_lame PRIVATE HAVE_XMMINTRIN_H _CRT_SECURE_NO_WARNINGS)
    else()
        # Mac/Linux: o mínimo que o autoconf poria no config.h; sem SSE (o .app universal também é arm64)
        file(WRITE "${CMAKE_BINARY_DIR}/lame_config/config.h"
            "#define STDC_HEADERS 1\n#define HAVE_STDINT_H 1\n#define HAVE_INTTYPES_H 1\n#define HAVE_LIMITS_H 1\n"
            "#define HAVE_STRING_H 1\n#define HAVE_STRCHR 1\n#define HAVE_MEMCPY 1\n#define HAVE_ERRNO_H 1\n"
            "#define HAVE_FCNTL_H 1\n#define HAVE_UNISTD_H 1\n#define USE_FAST_LOG 1\n#define ieee754_float32_t float\n")
        target_compile_options(whynot_lame PRIVATE -w)
    endif()

    target_include_directories(whynot_lame
        PUBLIC "${WHYNOT_LAME_DIR}/include"
        PRIVATE "${LAME_SRC}" "${CMAKE_BINARY_DIR}/lame_config")
    target_compile_definitions(whynot_lame PRIVATE HAVE_CONFIG_H NDEBUG)

    if(MSVC)
        target_compile_options(whynot_lame PRIVATE /W0)
    endif()

    set(WHYNOT_HAS_LAME ON)
else()
    message(STATUS "LAME não encontrado em ${WHYNOT_LAME_DIR}: o app compila sem exportar MP3")
endif()

# ASIO SDK 2.3.4 da Steinberg (licença dupla; usado pela GPLv3): só o iasiodrv.h, que o JUCE inclui.
set(WHYNOT_ASIO_SDK_DIR "${CMAKE_SOURCE_DIR}/external/asiosdk" CACHE PATH "Pasta do ASIO SDK")
set(WHYNOT_HAS_ASIO OFF)

if(WIN32 AND EXISTS "${WHYNOT_ASIO_SDK_DIR}/common/iasiodrv.h")
    set(WHYNOT_HAS_ASIO ON)
else()
    message(STATUS "ASIO SDK não encontrado em ${WHYNOT_ASIO_SDK_DIR}: o app compila só com WASAPI")
endif()

# demucs.cpp (MIT, Demucs v4 em C++) com o Eigen (MPL-2.0, só cabeçalhos): a separação de stems por IA (06/12).
# O modelo (84 MB) não entra no pacote: o app baixa na primeira vez (ver docs/licencas.md).
set(WHYNOT_DEMUCS_DIR "${CMAKE_SOURCE_DIR}/external/demucs.cpp" CACHE PATH "Código-fonte do demucs.cpp")
set(WHYNOT_EIGEN_DIR "${CMAKE_SOURCE_DIR}/external/eigen" CACHE PATH "Cabeçalhos do Eigen 3.4")
set(WHYNOT_HAS_DEMUCS OFF)

if(EXISTS "${WHYNOT_DEMUCS_DIR}/src/model.hpp" AND EXISTS "${WHYNOT_EIGEN_DIR}/Eigen/Dense")
    set(DEMUCS_SRC "${WHYNOT_DEMUCS_DIR}/src")
    add_library(whynot_demucs STATIC
        ${DEMUCS_SRC}/crosstransformer.cpp ${DEMUCS_SRC}/dsp.cpp ${DEMUCS_SRC}/encdec.cpp ${DEMUCS_SRC}/layers.cpp
        ${DEMUCS_SRC}/lstm.cpp ${DEMUCS_SRC}/model_apply.cpp ${DEMUCS_SRC}/model_inference.cpp ${DEMUCS_SRC}/model_load.cpp
        src/engine/StemDemucs.cpp)
    target_include_directories(whynot_demucs PRIVATE "${DEMUCS_SRC}" "${WHYNOT_EIGEN_DIR}")
    target_compile_definitions(whynot_demucs PRIVATE EIGEN_MPL2_ONLY _USE_MATH_DEFINES)

    if(MSVC)
        target_compile_options(whynot_demucs PRIVATE /W0 /openmp /arch:AVX2 /bigobj /utf-8 /EHsc)
    else()
        # Mac: sem OpenMP (o clang da Apple não traz); o paralelismo vem das threads por bloco do StemDemucs
        target_compile_options(whynot_demucs PRIVATE -w)
    endif()

    set(WHYNOT_HAS_DEMUCS ON)
else()
    message(STATUS "demucs.cpp ou Eigen não encontrados em external/: o app compila sem separar stems")
endif()

#==============================================================================
# O app
juce_add_gui_app(whynot_lab
    PRODUCT_NAME "WHYNOT LAB"
    COMPANY_NAME "WHYNOT"
    VERSION 0.2.0
    ICON_BIG assets/brand/whynot-icon.svg
    # Mac: sem a frase do microfone no Info.plist, o macOS fecha o app ao abrir a entrada de áudio
    BUNDLE_ID com.whynot.lab
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "A WHYNOT LAB usa a entrada de áudio para gravar voz e instrumentos."
    # Mac: sem App Nap (o macOS freia app em segundo plano; o par do keepFullCpuSpeed do Windows)
    PLIST_TO_MERGE "<plist><dict><key>NSAppSleepDisabled</key><true/></dict></plist>"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

juce_generate_juce_header(whynot_lab)

# Marca (logo do GUIDE WHYNOT) e fonte Montserrat (OFL) embutidas no executável.
juce_add_binary_data(whynot_assets
    HEADER_NAME WhynotAssets.h
    NAMESPACE WhynotAssets
    SOURCES
        assets/brand/whynot-logo-white.svg
        assets/brand/whynot-icon.svg
        assets/fonts/montserrat/Montserrat-Regular.ttf
        assets/fonts/montserrat/Montserrat-Medium.ttf
        assets/fonts/montserrat/Montserrat-SemiBold.ttf
        assets/fonts/montserrat/Montserrat-Bold.ttf)

set(WHYNOT_SOURCES
    src/app/Main.cpp
    src/app/AppController.cpp
    src/app/AutomationRecording.cpp
    src/app/CrashReport.cpp
    src/app/Favorites.cpp
    src/app/KeyMap.cpp
    src/app/SaveQueue.cpp
    src/app/Session.cpp
    src/app/SelfTest.cpp
    src/app/Updater.cpp
    src/app/WindowsPower.cpp
    src/app/selftest/Arpeggio.cpp
    src/app/selftest/AudioLogger.cpp
    src/app/selftest/AudioOffUi.cpp
    src/app/selftest/Automation.cpp
    src/app/selftest/AutomationRecord.cpp
    src/app/selftest/AutosaveGuard.cpp
    src/app/selftest/AutoPan.cpp
    src/app/selftest/AutomationClips.cpp
    src/app/selftest/AutomationShapes.cpp
    src/app/selftest/GuidedTour.cpp
    src/app/selftest/Maratona.cpp
    src/app/selftest/ProcessCounters.cpp
    src/app/selftest/MeterScope.cpp
    src/app/selftest/MasterLogger.cpp
    src/app/selftest/TransientSplit.cpp
    src/app/selftest/ChordFromNotes.cpp
    src/app/selftest/ExportKeepsOld.cpp
    src/app/selftest/ExportRangeCheck.cpp
    src/app/selftest/UndoInGesture.cpp
    src/app/selftest/HistoryClearGesture.cpp
    src/app/selftest/ScanBlockSaved.cpp
    src/app/selftest/WnlDamagedArrangement.cpp
    src/app/selftest/WnlClipOverflow.cpp
    src/app/selftest/TempoMapRange.cpp
    src/app/selftest/StepRecordWrap.cpp
    src/app/selftest/ScaleSnapShared.cpp
    src/app/selftest/IsolatedWindowHide.cpp
    src/app/selftest/IsolatedSlowState.cpp
    src/app/selftest/GestureOnDestroy.cpp
    src/app/selftest/IsolatedStateDeadline.cpp
    src/app/selftest/IsolatedReloadIdentity.cpp
    src/app/selftest/RenderRangeTempo.cpp
    src/app/selftest/PatternEndNotes.cpp
    src/app/selftest/UndoStashOnOpen.cpp
    src/app/selftest/TempoRenderBounce.cpp
    src/app/selftest/WnlNewerSchemaSave.cpp
    src/app/selftest/WnlHistoryFail.cpp
    src/app/selftest/AutomationRecordTempo.cpp
    src/app/selftest/FreezeTempoCurve.cpp
    src/app/selftest/MidiExportRamp.cpp
    src/app/selftest/MidiPreviewSmpte.cpp
    src/app/selftest/IsolatedPingLoad.cpp
    src/app/selftest/RecordTempoCurve.cpp
    src/app/selftest/FxTempoCurve.cpp
    src/app/selftest/IsolatedLatencyChange.cpp
    src/app/selftest/WnlUnknownValues.cpp
    src/app/selftest/FreezeSidechain.cpp
    src/app/selftest/MidiGlideTempo.cpp
    src/app/selftest/QuantizeHalfway.cpp
    src/app/selftest/RepeatSlide.cpp
    src/app/selftest/RepeatCurves.cpp
    src/app/selftest/SingleSlice.cpp
    src/app/selftest/SoloGroupSend.cpp
    src/app/selftest/SamplerDecimals.cpp
    src/app/selftest/SliceRootCents.cpp
    src/app/selftest/FreezeGroupSend.cpp
    src/app/selftest/SplitGainCurve.cpp
    src/app/selftest/ShapeOutside.cpp
    src/app/selftest/LibraryMetaCase.cpp
    src/app/selftest/CopyClipSettings.cpp
    src/app/selftest/ReverseGainCurve.cpp
    src/app/selftest/AutomationSpace.cpp
    src/app/selftest/BrowserFindStale.cpp
    src/app/selftest/LibraryKeySearch.cpp
    src/app/selftest/HangWatch.cpp
    src/app/selftest/ThreadCycles.cpp
    src/app/selftest/MidiBendRest.cpp
    src/app/selftest/ExportRangeTail.cpp
    src/app/selftest/OggClipWarning.cpp
    src/app/selftest/PluginDuplicateState.cpp
    src/app/selftest/ReportLocked.cpp
    src/app/selftest/OpenWithoutDelete.cpp
    src/app/selftest/SoundCacheLocked.cpp
    src/app/selftest/TakeLocked.cpp
    src/app/selftest/SessionMarkerLocked.cpp
    src/app/selftest/SettingsLocked.cpp
    src/app/selftest/PluginMissingNotice.cpp
    src/app/selftest/QuantizeEdge.cpp
    src/app/selftest/TransposeEdge.cpp
    src/app/selftest/Mixer128.cpp
    src/app/selftest/TempoSplit.cpp
    src/app/selftest/BackgroundSave.cpp
    src/app/selftest/BeatInteiro.cpp
    src/app/selftest/DesfazerEdit.cpp
    src/app/selftest/BeatKey.cpp
    src/app/selftest/BeginnerTips.cpp
    src/app/selftest/BpmLive.cpp
    src/app/selftest/ChannelDuplicate.cpp
    src/app/selftest/CheckLoudness.cpp
    src/app/selftest/CheckMix.cpp
    src/app/selftest/CheckMono.cpp
    src/app/selftest/CommandParams.cpp
    src/app/selftest/Cleanup.cpp
    src/app/selftest/ChannelColour.cpp
    src/app/selftest/Community.cpp
    src/app/selftest/Composition.cpp
    src/app/selftest/Control.cpp
    src/app/selftest/Core.cpp
    src/app/selftest/CrashNotice.cpp
    src/app/selftest/Design.cpp
    src/app/selftest/Examples.cpp
    src/app/selftest/Favorites.cpp
    src/app/selftest/Finishing.cpp
    src/app/selftest/FlacExport.cpp
    src/app/selftest/FluidMixer.cpp
    src/app/selftest/Fluidity.cpp
    src/app/selftest/FollowRhythm.cpp
    src/app/selftest/GainReduction.cpp
    src/app/selftest/Groove.cpp
    src/app/selftest/Groups.cpp
    src/app/selftest/HeavyProject.cpp
    src/app/selftest/Ideas.cpp
    src/app/selftest/ItemChannel.cpp
    src/app/selftest/Isolated.cpp
    src/app/selftest/KitOffUi.cpp
    src/app/selftest/SoundOffUi.cpp
    src/app/selftest/LatencyAlign.cpp
    src/app/selftest/Library.cpp
    src/app/selftest/Load.cpp
    src/app/selftest/MidiChannel.cpp
    src/app/selftest/Mixing.cpp
    src/app/selftest/NanGuardTrack.cpp
    src/app/selftest/NoteChop.cpp
    src/app/selftest/NoteFlip.cpp
    src/app/selftest/NoteLengths.cpp
    src/app/selftest/NoteQuantize.cpp
    src/app/selftest/NoteShuffle.cpp
    src/app/selftest/NoteStretch.cpp
    src/app/selftest/NoteThin.cpp
    src/app/selftest/NoteTrim.cpp
    src/app/selftest/NoteTune.cpp
    src/app/selftest/OggExport.cpp
    src/app/selftest/Palette.cpp
    src/app/selftest/PatternDouble.cpp
    src/app/selftest/Performance.cpp
    src/app/selftest/Piano.cpp
    src/app/selftest/Picote.cpp
    src/app/selftest/PitchBend.cpp
    src/app/selftest/PlayHint.cpp
    src/app/selftest/PlaylistBlocks.cpp
    src/app/selftest/PluginGlide.cpp
    src/app/selftest/Plugins.cpp
    src/app/selftest/PluginStress.cpp
    src/app/selftest/PluginWindowSave.cpp
    src/app/selftest/PortaGlide.cpp
    src/app/selftest/Producer.cpp
    src/app/selftest/ProducerPiano.cpp
    src/app/selftest/RackFilter.cpp
    src/app/selftest/Recording.cpp
    src/app/selftest/RenderPack.cpp
    src/app/selftest/ProducerTag.cpp
    src/app/selftest/Robustness.cpp
    src/app/selftest/Sampler.cpp
    src/app/selftest/SamplerBend.cpp
    src/app/selftest/ScaleSnap.cpp
    src/app/selftest/ScreenNotices.cpp
    src/app/selftest/SidechainDuck.cpp
    src/app/selftest/SoundTags.cpp
    src/app/selftest/Tempo.cpp
    src/app/selftest/Templates.cpp
    src/app/selftest/SelfTestKit.cpp
    src/app/selftest/SimilarSounds.cpp
    src/app/selftest/Arrangements.cpp
    src/app/selftest/PluginOnTop.cpp
    src/app/selftest/AutosavePlay.cpp
    src/app/selftest/LiveChord.cpp
    src/app/selftest/InsertSolo.cpp
    src/app/selftest/GainCurve.cpp
    src/app/selftest/AudioQuantize.cpp
    src/app/selftest/MidiComping.cpp
    src/app/selftest/SamplerFilter.cpp
    src/app/selftest/SamplerLfo.cpp
    src/app/selftest/SamplerLfoSync.cpp
    src/app/selftest/Slicing.cpp
    src/app/selftest/Startup.cpp
    src/app/selftest/Stems.cpp
    src/app/selftest/StepFill.cpp
    src/app/selftest/StepFine.cpp
    src/app/selftest/SynthFxOnDemand.cpp
    src/app/selftest/StepGate.cpp
    src/app/selftest/StepHumanize.cpp
    src/app/selftest/StepMod.cpp
    src/app/selftest/StepRamp.cpp
    src/app/selftest/StepRecord.cpp
    src/app/selftest/StepShift.cpp
    src/app/selftest/StepTransform.cpp
    src/app/selftest/StepTriplet.cpp
    src/app/selftest/Stretch.cpp
    src/app/selftest/Synth.cpp
    src/app/selftest/Tune.cpp
    src/app/selftest/Update.cpp
    src/app/selftest/UxReview.cpp
    src/app/selftest/VelocityShape.cpp
    src/app/selftest/Vocoder.cpp
    src/app/selftest/MidiScaleSnap.cpp
    src/app/selftest/NoteRepeat.cpp
    src/app/selftest/MidiPreview.cpp
    src/app/selftest/Declip.cpp
    src/app/selftest/NotePan.cpp
    src/app/selftest/NoteRelease.cpp
    src/app/selftest/Deverb.cpp
    src/app/selftest/EnvFilter.cpp
    src/app/selftest/NoteNames.cpp
    src/app/selftest/TimingKit.cpp
    src/app/selftest/PeakController.cpp
    src/app/selftest/PanShape.cpp
    src/app/selftest/FormulaController.cpp
    src/app/selftest/EventEditor.cpp
    src/app/selftest/ZipperCheck.cpp
    src/app/selftest/CpuBudget.cpp
    src/app/selftest/CpuClock.cpp
    src/app/selftest/PatternGate.cpp
    src/app/selftest/PianoKeysLit.cpp
    src/app/selftest/PlayheadHeard.cpp
    src/app/selftest/MixerVolumeShown.cpp
    src/app/selftest/MeterTuner.cpp
    src/app/selftest/AutomationCapture.cpp
    src/app/selftest/ThreadStop.cpp
    src/app/selftest/PlaylistGlide.cpp
    src/app/selftest/InsertAB.cpp
    src/app/selftest/TrackOrder.cpp
    src/app/selftest/SettingsProjectsDisk.cpp
    src/app/selftest/Voice.cpp
    src/app/selftest/VoiceChain.cpp
    src/app/selftest/VoicePlaylist.cpp
    src/app/selftest/WarpCapture.cpp
    src/app/selftest/WnlFuzz.cpp
    src/commands/AutomationCommands.cpp
    src/commands/BeatCommands.cpp
    src/commands/AudioMidiCommands.cpp
    src/commands/BrowserCommands.cpp
    src/commands/CommandRegistry.cpp
    src/commands/CoreCommands.cpp
    src/commands/CompositionCommands.cpp
    src/commands/DeviceCommands.cpp
    src/commands/ExportCommands.cpp
    src/commands/FavoritesCommands.cpp
    src/commands/GrooveCommands.cpp
    src/commands/GroupCommands.cpp
    src/commands/PluginCommands.cpp
    src/commands/MixCommands.cpp
    src/commands/IdeasCommands.cpp
    src/commands/LayerCommands.cpp
    src/commands/LibraryCommands.cpp
    src/commands/MidiLearnCommands.cpp
    src/commands/NoteTuneCommands.cpp
    src/commands/SynthCommands.cpp
    src/commands/PerformanceCommands.cpp
    src/commands/PianoCommands.cpp
    src/commands/PitchBendCommands.cpp
    src/commands/PlaylistEditCommands.cpp
    src/commands/RecordCommands.cpp
    src/commands/SliceCommands.cpp
    src/commands/StemCommands.cpp
    src/commands/TemplateCommands.cpp
    src/common/Log.cpp
    src/control/AudioPreview.cpp
    src/control/CommandGate.cpp
    src/control/CommandPolicy.cpp
    src/control/ControlLog.cpp
    src/control/ControlPlatform.cpp
    src/control/ControlPolicy.cpp
    src/control/ControlServer.cpp
    src/control/WsProtocol.cpp
    src/dsp/Color.cpp
    src/dsp/Console.cpp
    src/dsp/Denoise.cpp
    src/dsp/Dynamics.cpp
    src/dsp/TransientSplit.cpp
    src/dsp/DynamicEq.cpp
    src/dsp/Enhance.cpp
    src/dsp/EqProcessor.cpp
    src/dsp/FxCatalog.cpp
    src/dsp/FxHost.cpp
    src/dsp/Gate.cpp
    src/dsp/Grit.cpp
    src/dsp/LoudnessMeter.cpp
    src/dsp/Master.cpp
    src/dsp/Modulation.cpp
    src/dsp/Rhythm.cpp
    src/dsp/Multiband.cpp
    src/dsp/NoteTune.cpp
    src/dsp/PitchDetect.cpp
    src/dsp/Space.cpp
    src/dsp/Tune.cpp
    src/dsp/Vintage.cpp
    src/dsp/Vocal.cpp
    src/dsp/Vocoder.cpp
    src/dsp/VoicePitch.cpp
    src/ideas/Analysis.cpp
    src/ideas/Generator.cpp
    src/ideas/Genres.cpp
    src/ideas/KeyDetect.cpp
    src/ideas/Prompt.cpp
    src/ideas/Theory.cpp
    src/library/DeckPlayer.cpp
    src/library/Examples.cpp
    src/library/ImportDialog.cpp
    src/library/PreviewRenderer.cpp
    src/library/ProjectImport.cpp
    src/library/ProjectIndex.cpp
    src/library/ProjectLibrary.cpp
    src/library/ProjectsView.cpp
    src/library/SoundTags.cpp
    src/library/SystemMemory.cpp
    src/library/Templates.cpp
    src/engine/AudioToMidi.cpp
    src/engine/BeatKey.cpp
    src/engine/Exporter.cpp
    src/engine/KitGenerator.cpp
    src/engine/MidiExport.cpp
    src/engine/MidiImport.cpp
    src/engine/MidiPreview.cpp
    src/engine/Mp3Encoder.cpp
    src/engine/PianoLibrary.cpp
    src/engine/PluginHost.cpp
    src/engine/Projector.cpp
    src/engine/SampleAnalysis.cpp
    src/engine/SampleCache.cpp
    src/engine/SoundInfo.cpp
    src/engine/StemSeparator.cpp
    src/engine/SynthFavorites.cpp
    src/engine/UserMix.cpp
    src/engine/WhynotFx.cpp
    src/engine/PreviewPlayer.cpp
    src/engine/WhynotPiano.cpp
    src/engine/WhynotSampler.cpp
    src/engine/WhynotSynth.cpp
    src/model/WnlFormat.cpp
    src/plugins/IsolatedPlugin.cpp
    src/plugins/PluginCatalog.cpp
    src/synth/Presets3Osc.cpp
    src/synth/Presets808Bass.cpp
    src/synth/PresetsFinal.cpp
    src/synth/PresetsGenres.cpp
    src/synth/PresetsKeys.cpp
    src/synth/PresetsLeads.cpp
    src/synth/PresetsMore.cpp
    src/synth/PresetsNewGenres.cpp
    src/synth/PresetsPads.cpp
    src/synth/Synth.cpp
    src/synth/SynthMeasure.cpp
    src/synth/SynthParams.cpp
    src/synth/SynthPresets.cpp
    src/synth/Wavetables.cpp
    src/record/InputRecorder.cpp
    src/record/MasterLog.cpp
    src/record/NoteTuneFiles.cpp
    src/record/RecordEngine.cpp
    src/ui/AiBridgeUi.cpp
    src/ui/AutomationLanes.cpp
    src/ui/BeatKeyNotice.cpp
    src/ui/BlockProperties.cpp
    src/ui/ChannelRack.cpp
    src/ui/CommandPalette.cpp
    src/ui/ControlMenu.cpp
    src/ui/Controls.cpp
    src/ui/DeviceSettings.cpp
    src/ui/EventList.cpp
    src/ui/ExportDialogs.cpp
    src/ui/Fluid.cpp
    src/ui/FavoriteStar.cpp
    src/ui/fx/FxEditor.cpp
    src/ui/fx/FxVisuals.cpp
    src/ui/fx/FxWidgets.cpp
    src/ui/fx/InsertPanel.cpp
    src/ui/GuidedTour.cpp
    src/ui/Icons.cpp
    src/ui/LevelMeter.cpp
    src/ui/MainComponent.cpp
    src/ui/MainWindow.cpp
    src/ui/MidiImportDialog.cpp
    src/ui/MidiLearnMenu.cpp
    src/ui/IdeasPanel.cpp
    src/ui/MixerView.cpp
    src/ui/NoteTuneEditor.cpp
    src/ui/PianoRoll.cpp
    src/ui/Playlist.cpp
    src/ui/PlaylistAntes.cpp
    src/ui/PluginBrowser.cpp
    src/ui/PluginWindow.cpp
    src/ui/SampleBrowser.cpp
    src/ui/SamplerPanel.cpp
    src/ui/ShortcutEditor.cpp
    src/ui/SplashWindow.cpp
    src/ui/StatusBar.cpp
    src/ui/StemsUi.cpp
    src/ui/synth/SynthBrowser.cpp
    src/ui/synth/SynthEditor.cpp
    src/ui/synth/SynthVisuals.cpp
    src/ui/Theme.cpp
    src/ui/TransportBar.cpp
    src/ui/ViewRail.cpp
    src/ui/WelcomeCard.cpp
    src/ui/WindowOwner.cpp)

target_sources(whynot_lab PRIVATE ${WHYNOT_SOURCES})

target_compile_definitions(whynot_lab PRIVATE
    DONT_SET_USING_JUCE_NAMESPACE=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:whynot_lab,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:whynot_lab,JUCE_VERSION>")

# Mac: além do VST3, os plugins AU (muitos plugins do Mac só vêm assim). O scan pede a lista ao sistema.
if(APPLE)
    target_compile_definitions(whynot_lab PRIVATE JUCE_PLUGINHOST_AU=1)
endif()

# Fluidez no Mac: o CoreGraphics padrão junta tudo o que sujou num quadro num retângulo só. A agulha no meio,
# o transporte no topo e os medidores do mixer viram a janela inteira, repintada a cada VBlank (60 ou 120 Hz).
# Com esta opção o JUCE pinta cada área separada (camada Metal), como no Windows. Números no autoteste, seção Fluidez.
if(APPLE)
    target_compile_definitions(whynot_lab PRIVATE JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)
endif()

# Esticar o áudio no tempo sem mudar o tom (pedidos de 21/10): o signalsmith-stretch (MIT) já vem no Tracktion.
target_compile_definitions(whynot_lab PRIVATE TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1)

# a prova de queda (mcp/test/queda.test.ts): só o CI liga; o tools/portatil/montar-pacote.ps1 recusa um exe com os ganchos
if(WHYNOT_TEST_HOOKS)
    target_compile_definitions(whynot_lab PRIVATE WHYNOT_TEST_HOOKS=1)
endif()

# O commit no registro de queda (src/app/Main.cpp, item 7): lido no configure; sem git, "sem-commit".
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                OUTPUT_VARIABLE WHYNOT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT WHYNOT_COMMIT)
    set(WHYNOT_COMMIT "sem-commit")
endif()
# Só no Main.cpp, o único que usa: no alvo inteiro, cada commit mudava a linha de todos os fontes e o build
# (e o cache do CI) recompilava o app do zero.
set_source_files_properties(src/app/Main.cpp PROPERTIES COMPILE_DEFINITIONS "WHYNOT_COMMIT=\"${WHYNOT_COMMIT}\"")

target_link_libraries(whynot_lab PRIVATE
    whynot_assets
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_cryptography
    juce::juce_recommended_config_flags)

if(WHYNOT_HAS_ASIO)
    target_compile_definitions(whynot_lab PRIVATE JUCE_ASIO=1)
    target_include_directories(whynot_lab PRIVATE "${WHYNOT_ASIO_SDK_DIR}/common")
endif()

if(WHYNOT_HAS_DEMUCS)
    target_link_libraries(whynot_lab PRIVATE whynot_demucs)
    target_compile_definitions(whynot_lab PRIVATE WHYNOT_HAS_DEMUCS=1)
endif()

if(WHYNOT_HAS_LAME)
    target_link_libraries(whynot_lab PRIVATE whynot_lame)
    target_compile_definitions(whynot_lab PRIVATE WHYNOT_HAS_LAME=1)
endif()

if(MSVC)
    # Literais em UTF-8 (textos em português) e avisos no nível 4 só no nosso código.
    target_compile_options(whynot_lab PRIVATE /utf-8)
    set_source_files_properties(${WHYNOT_SOURCES} PROPERTIES COMPILE_OPTIONS "/W4")
endif()

# CI: aviso vira erro só nos nossos fontes (a propriedade é por arquivo, como o /W4 acima).
if(WHYNOT_WERROR AND MSVC)
    set_property(SOURCE ${WHYNOT_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "/WX")
endif()
