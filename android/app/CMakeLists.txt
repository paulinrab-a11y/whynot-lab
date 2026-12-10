# A WHYNOT LAB como biblioteca nativa do Android (libjuce_jni.so), compilada pelo Gradle.
# O JUCE carrega a biblioteca por esse nome (com.rmsl.juce.Java: System.loadLibrary("juce_jni")).
cmake_minimum_required(VERSION 3.25)

project(WhynotLabAndroid VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(WNL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

add_subdirectory("${WNL_ROOT}/external/tracktion_engine/modules/juce" juce EXCLUDE_FROM_ALL)
add_subdirectory("${WNL_ROOT}/external/tracktion_engine/modules" tracktion EXCLUDE_FROM_ALL)

# shortcut: as listas de fontes e de recursos são lidas do CMakeLists.txt raiz como texto, para não existirem
# duas cópias. Se o formato de lá mudar, trocar por um arquivo .cmake incluído pelos dois (pede o ok do núcleo).
file(READ "${WNL_ROOT}/CMakeLists.txt" whynot_root_cmake)
# arquivo novo na raiz: sem isto o Gradle não reconfigura e o link falha (símbolo indefinido)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WNL_ROOT}/CMakeLists.txt")

function(whynot_list_from_root out pattern)
    string(REGEX MATCH "${pattern}" found "${whynot_root_cmake}")
    if(NOT found)
        message(FATAL_ERROR "Lista não encontrada no CMakeLists.txt raiz: ${pattern}")
    endif()
    string(REGEX REPLACE "[ \t\r\n]+" ";" items "${CMAKE_MATCH_1}")
    list(FILTER items EXCLUDE REGEX "^$")
    list(TRANSFORM items PREPEND "${WNL_ROOT}/")
    set(${out} ${items} PARENT_SCOPE)
endfunction()

whynot_list_from_root(WHYNOT_SOURCES "set\\(WHYNOT_SOURCES([^)]*)\\)")
whynot_list_from_root(WHYNOT_ASSETS "juce_add_binary_data\\(whynot_assets[^)]*SOURCES([^)]*)\\)")

# O autoteste gira o loop de mensagens por dentro (runDispatchLoopUntil), o que o Android não tem: fica no Windows.
list(FILTER WHYNOT_SOURCES EXCLUDE REGEX "/src/app/(SelfTest\\.cpp|selftest/)")

juce_add_binary_data(whynot_assets
    HEADER_NAME WhynotAssets.h
    NAMESPACE WhynotAssets
    SOURCES ${WHYNOT_ASSETS})

juce_add_gui_app(juce_jni
    PRODUCT_NAME "WHYNOT LAB"
    COMPANY_NAME "WHYNOT"
    VERSION 0.1.0
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

juce_generate_juce_header(juce_jni)

target_sources(juce_jni PRIVATE ${WHYNOT_SOURCES})

# LAME 3.100 (LGPL), o MP3: as mesmas fontes do Windows, com um config.h para o clang do NDK (marco 5).
set(WHYNOT_LAME_DIR "${WNL_ROOT}/external/lame-3.100")

if(EXISTS "${WHYNOT_LAME_DIR}/include/lame.h")
    set(LAME_SRC "${WHYNOT_LAME_DIR}/libmp3lame")
    add_library(whynot_lame STATIC
        ${LAME_SRC}/bitstream.c ${LAME_SRC}/encoder.c ${LAME_SRC}/fft.c ${LAME_SRC}/gain_analysis.c
        ${LAME_SRC}/id3tag.c ${LAME_SRC}/lame.c ${LAME_SRC}/newmdct.c ${LAME_SRC}/psymodel.c
        ${LAME_SRC}/quantize.c ${LAME_SRC}/quantize_pvt.c ${LAME_SRC}/vector/xmm_quantize_sub.c
        ${LAME_SRC}/set_get.c ${LAME_SRC}/vbrquantize.c ${LAME_SRC}/reservoir.c ${LAME_SRC}/tables.c
        ${LAME_SRC}/takehiro.c ${LAME_SRC}/util.c ${LAME_SRC}/mpglib_interface.c ${LAME_SRC}/VbrTag.c
        ${LAME_SRC}/presets.c ${LAME_SRC}/version.c)
    target_include_directories(whynot_lame
        PUBLIC "${WHYNOT_LAME_DIR}/include"
        PRIVATE "${LAME_SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/lame")
    target_compile_definitions(whynot_lame PRIVATE HAVE_CONFIG_H NDEBUG)
    target_compile_options(whynot_lame PRIVATE -w)
    set(WHYNOT_HAS_LAME ON)
else()
    message(WARNING "LAME não encontrado em ${WHYNOT_LAME_DIR}: o APK sai sem MP3")
    set(WHYNOT_HAS_LAME OFF)
endif()

# O commit no registro de queda (src/app/Main.cpp), como no CMakeLists.txt raiz; sem git, "sem-commit".
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${WNL_ROOT}
                OUTPUT_VARIABLE WHYNOT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT WHYNOT_COMMIT)
    set(WHYNOT_COMMIT "sem-commit")
endif()
target_compile_definitions(juce_jni PRIVATE WHYNOT_COMMIT="${WHYNOT_COMMIT}")

# Igual ao Windows, menos o que não existe no Android: VST3, ASIO e loops modais (o JUCE força 0).
target_compile_definitions(juce_jni PRIVATE
    DONT_SET_USING_JUCE_NAMESPACE=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_PLUGINHOST_VST3=0
    JUCE_CONTENT_SHARING=1   # o "Compartilhar" do WAV exportado (marco 4): precisa do provider no manifesto
    JUCE_CORE_INCLUDE_JNI_HELPERS=1   # ChosenFile.h lista pastas content:// pelo DocumentsContract
    JUCE_APPLICATION_NAME_STRING="WHYNOT LAB"
    JUCE_APPLICATION_VERSION_STRING="0.1.0"
    TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1)

target_link_libraries(juce_jni PRIVATE
    whynot_assets
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_cryptography   # o SHA-256 do Updater.cpp (a atualização em si fica desligada no Android)
    juce::juce_recommended_config_flags)

if(WHYNOT_HAS_LAME)
    target_link_libraries(juce_jni PRIVATE whynot_lame)
    target_compile_definitions(juce_jni PRIVATE WHYNOT_HAS_LAME=1)
endif()
