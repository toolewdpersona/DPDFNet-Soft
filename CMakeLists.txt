cmake_minimum_required(VERSION 3.22)
project(DpdfNetSoft VERSION 1.0.0 LANGUAGES C CXX)
# JUCE 8.0.10, Outsidepro Arts DPDFNet v1.0.0 and Microsoft's win-x64
# Microsoft.ML.OnnxRuntime 1.23.2 NuGet package (extracted).
set(INT8_NATIVE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dpdf-int8/native")
option(DPDF_LITE "Build the single-model DPDFNet2 HR INT8 edition" OFF)
set(plugin_name "DPDFNet Soft")
set(plugin_code Dps1)
set(bundle_id "audio.dpdfnetsoft.vst3")
set(dependencies JUCE_DIR DPDF_DIR)
set(families dpdfnet2_48khz_hr)
if(DPDF_LITE)
  set(plugin_name "DPDFNet Soft Lite")
  set(plugin_code Dpl1)
  set(bundle_id "audio.dpdfnetsoft.lite.vst3")
else()
  list(APPEND dependencies ORT_DIR)
  list(APPEND families dpdfnet8_48khz_hr)
endif()
foreach(dependency IN LISTS dependencies)
  if(NOT IS_DIRECTORY "${${dependency}}")
    message(FATAL_ERROR "Set ${dependency} to the dependency source directory")
  endif()
endforeach()
add_subdirectory("${JUCE_DIR}" juce EXCLUDE_FROM_ALL)
juce_add_plugin(DpdfNetSoft COMPANY_NAME "DPDFNet Soft" PRODUCT_NAME "${plugin_name}"
  BUNDLE_ID "${bundle_id}" PLUGIN_MANUFACTURER_CODE StDt PLUGIN_CODE ${plugin_code}
  FORMATS VST3 VST3_CATEGORIES Fx Restoration)
# JUCE 8.0.10 omits its version info input from the Windows RC build rule.
get_target_property(juce_sources DpdfNetSoft JUCE_GENERATED_SOURCES_DIRECTORY)
get_target_property(juce_info DpdfNetSoft JUCE_INFO_FILE)
add_custom_command(OUTPUT "${juce_sources}/DpdfNetSoft_resources.rc" APPEND DEPENDS "${juce_info}")
target_sources(DpdfNetSoft_VST3 PRIVATE WindowIcon.rc)
target_link_options(DpdfNetSoft_VST3 PRIVATE "/PDBALTPATH:%_PDB%")
target_include_directories(DpdfNetSoft_VST3 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set(dsp "${DPDF_DIR}/src/dsp")
target_include_directories(DpdfNetSoft PRIVATE "${dsp}")
target_sources(DpdfNetSoft PRIVATE Processor.cpp "${dsp}/rfft.cc")
target_compile_definitions(DpdfNetSoft PRIVATE DPDF_LITE=$<BOOL:${DPDF_LITE}>)
if(NOT DPDF_LITE)
  file(COPY "${ORT_DIR}/build/native/include/" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/include/onnxruntime")
  target_include_directories(DpdfNetSoft PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/include")
  target_sources(DpdfNetSoft PRIVATE "${dsp}/DpdfModel.cpp" "${dsp}/DpdfDenoiser.cpp"
    "${dsp}/StftProcessor.cpp" "${dsp}/resample.cc")
endif()
target_compile_features(DpdfNetSoft PRIVATE cxx_std_20)
target_compile_options(DpdfNetSoft PRIVATE /utf-8 /MP4)
target_compile_definitions(DpdfNetSoft PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 ORT_API_MANUAL_INIT NOMINMAX)
set(runtime "${INT8_NATIVE_DIR}/runtime")
set(artifacts "${INT8_NATIVE_DIR}/artifacts/v1")
add_library(DpdfNative STATIC "${runtime}/dpdf_dprnn.c" "${runtime}/extended_ops.c" "${runtime}/full_ops.c"
  "${runtime}/avx2.c" "${runtime}/fp16.c" "${runtime}/int8.c")
set_source_files_properties("${runtime}/avx2.c" "${runtime}/fp16.c" "${runtime}/int8.c" PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
target_compile_definitions(DpdfNative PRIVATE DPDF_X86_DISPATCH)
target_include_directories(DpdfNative PUBLIC "${runtime}" "${artifacts}")
target_compile_features(DpdfNative PRIVATE c_std_11)
foreach(model IN LISTS families)
  add_library(${model} OBJECT "${artifacts}/${model}/generated_model.c")
  target_compile_features(${model} PRIVATE c_std_11)
  target_compile_definitions(${model} PRIVATE DPDF_X86_DISPATCH)
  target_include_directories(${model} PRIVATE "${runtime}")
  target_sources(DpdfNative PRIVATE $<TARGET_OBJECTS:${model}>)
endforeach()
target_link_libraries(DpdfNetSoft PRIVATE DpdfNative juce::juce_audio_processors juce::juce_dsp dwmapi advapi32 bcrypt)
# Pin the bytes of every model. An existing verified download is reused by CMake.
set(weights_url "https://raw.githubusercontent.com/ceva-ip/DPDFNet/6a5dbd3ea5dbea88c30a2be8e7c689b5eb26b533/native_inference/artifacts/v1")
set(onnx_url "https://huggingface.co/Ceva-IP/DPDFNet/resolve/main/onnx")
set(model_dir "${CMAKE_BINARY_DIR}/models")
file(MAKE_DIRECTORY "${model_dir}")
function(fetch_model name url digest)
  file(DOWNLOAD "${url}" "${model_dir}/${name}" EXPECTED_HASH "SHA256=${digest}" TLS_VERIFY ON)
endfunction()
if(NOT DPDF_LITE)
  fetch_model(dpdfnet2_48khz_hr.onnx "${onnx_url}/dpdfnet2_48khz_hr.onnx" 7f0575a5cec0ba4ffd8f8bd657e06d007e4ccdd955d76faab922b9d3291dc14b)
  fetch_model(dpdfnet8_48khz_hr.onnx "${onnx_url}/dpdfnet8_48khz_hr.onnx" 7b3afbb260a08fe9af3d16e3bda992971be1e7e951d1dee7c2d235f5c43f5631)
  fetch_model(dpdfnet8_48khz_hr.weights.f32 "${weights_url}/dpdfnet8_48khz_hr/weights.f32" 5a5bb67a8619090c54dc2793536fe813fe38123b236d445f3433aafe3075529d)
endif()
fetch_model(dpdfnet2_48khz_hr.weights.f32 "${weights_url}/dpdfnet2_48khz_hr/weights.f32" cb7248b8fccbff7b32f254ec2ed0061e604514b2ccd98d997cd081a876424e7b)
# Preserve the licence texts from the same JUCE tree used to build the plugin.
set(licence_dir "${CMAKE_CURRENT_BINARY_DIR}/distribution-licenses")
file(MAKE_DIRECTORY "${licence_dir}")
function(juce_licence source name)
  configure_file("${JUCE_DIR}/modules/${source}" "${licence_dir}/${name}" COPYONLY)
endfunction()
configure_file(LICENSE "${licence_dir}/AGPL-3.0.txt" COPYONLY)
configure_file(licenses/GPL-3.0.txt "${licence_dir}/GPL-3.0.txt" COPYONLY)
configure_file(licenses/HushMic-MIT.txt "${licence_dir}/HushMic-MIT.txt" COPYONLY)
juce_licence(juce_audio_processors/format_types/VST3_SDK/LICENSE.txt Steinberg-VST3.txt)
juce_licence(juce_graphics/fonts/harfbuzz/COPYING HarfBuzz.txt)
juce_licence(juce_graphics/unicode/sheenbidi/LICENSE SheenBidi.txt)
juce_licence(juce_graphics/image_formats/pnglib/LICENSE libpng.txt)
juce_licence(juce_graphics/image_formats/jpglib/README IJG.txt)
juce_licence(juce_core/zip/zlib/LICENSE zlib.txt)
juce_licence("juce_audio_formats/codecs/flac/Flac Licence.txt" FLAC.txt)
juce_licence("juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt" OggVorbis.txt)
set(resources "$<TARGET_FILE_DIR:DpdfNetSoft_VST3>/../Resources")
add_custom_command(TARGET DpdfNetSoft_VST3 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${resources}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${licence_dir}" "${resources}/licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "${resources}/THIRD_PARTY_NOTICES.md"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${model_dir}/dpdfnet2_48khz_hr.weights.f32" "${resources}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${INT8_NATIVE_DIR}/LICENSE" "${resources}/LICENSE-dpdf-native.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dpdf-int8/THIRD_PARTY.md" "${resources}/NOTICE-dpdf-voice.md"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dpdf-int8/LICENSE-MIT" "${resources}/LICENSE-dpdf-voice-MIT.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${JUCE_DIR}/LICENSE.md" "${resources}/LICENSE-juce.md"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DPDF_DIR}/LICENSE" "${resources}/LICENSE-dpdfnet-vst.txt")
if(NOT DPDF_LITE)
  add_custom_command(TARGET DpdfNetSoft_VST3 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${model_dir}/dpdfnet8_48khz_hr.weights.f32" "${resources}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_DIR}/runtimes/win-x64/native/onnxruntime.dll" "${resources}/onnxruntime.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${model_dir}/dpdfnet8_48khz_hr.onnx" "${resources}/dpdfnet8_48khz_hr.onnx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${model_dir}/dpdfnet2_48khz_hr.onnx" "${resources}/dpdfnet2_48khz_hr.onnx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_DIR}/ThirdPartyNotices.txt" "${resources}/NOTICE-onnxruntime.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_DIR}/LICENSE" "${resources}/LICENSE-onnxruntime.txt"
  )
endif()
