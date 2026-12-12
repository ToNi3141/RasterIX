cmake_minimum_required(VERSION 3.14)

find_program(VERILATOR_EXECUTABLE verilator REQUIRED)

set(RTL_DIR ${CMAKE_SOURCE_DIR}/rtl)
set(RTL_RASTERIX ${RTL_DIR}/RasterIX)
set(RTL_FLOAT ${RTL_DIR}/Float/rtl/float)
set(RTL_DISPLAY ${RTL_DIR}/Display)
set(RTL_UTIL ${RTL_DIR}/Util)
set(RTL_3RDPARTY ${RTL_DIR}/3rdParty)

set(COMMON_VERILATOR_INCLUDES
    -I${RTL_RASTERIX}
    -I${RTL_FLOAT}
    -I${RTL_UTIL}
    -I${RTL_3RDPARTY}
)

# Function to create a Verilator test
# Verilator is executed during build, not during cmake
# Arguments: TEST_NAME TOP_MODULE VERILOG_FILE [EXTRA_INCLUDES...]
function(add_verilator_test TEST_NAME TOP_MODULE VERILOG_FILE)
    set(EXTRA_INCLUDES ${ARGN})
    
    # Convert extra includes to -I flags
    set(EXTRA_INCLUDE_FLAGS "")
    foreach(INC ${EXTRA_INCLUDES})
        list(APPEND EXTRA_INCLUDE_FLAGS -I${INC})
    endforeach()
    
    set(OBJ_DIR ${CMAKE_CURRENT_BINARY_DIR}/obj_dir_${TEST_NAME})
    set(VERILATED_EXECUTABLE ${OBJ_DIR}/V${TOP_MODULE})
    
    # Custom command: Call Verilator with --exe (complete executable)
    add_custom_command(
        OUTPUT ${VERILATED_EXECUTABLE}
        COMMAND ${VERILATOR_EXECUTABLE}
            -DUNITTEST
            -CFLAGS -std=c++20
            --cc
            --exe
            --Mdir ${OBJ_DIR}
            ${COMMON_VERILATOR_INCLUDES}
            ${EXTRA_INCLUDE_FLAGS}
            --top-module ${TOP_MODULE}
            ${VERILOG_FILE}
            ${CMAKE_CURRENT_SOURCE_DIR}/cpp/sim_${TOP_MODULE}.cpp
        COMMAND make -C ${OBJ_DIR} -f V${TOP_MODULE}.mk
        DEPENDS ${VERILOG_FILE} ${EXTRA_SOURCES} ${EXTRA_INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR}/cpp/sim_${TOP_MODULE}.cpp
                ${CMAKE_CURRENT_SOURCE_DIR}/cpp/general.hpp
        COMMENT "Verilating and building ${TOP_MODULE}..."
        VERBATIM
    )
    
    # Custom target for the executable
    add_custom_target(${TEST_NAME} ALL DEPENDS ${VERILATED_EXECUTABLE})
    
    add_test(NAME ${TEST_NAME} COMMAND ${VERILATED_EXECUTABLE})
endfunction()

# Register tests
add_verilator_test(frameStreamingCore FrameStreamingCore ${RTL_RASTERIX}/FrameStreamingCore.v)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/obj_dir_frameStreamingCore/VFrameStreamingCore
    APPEND
    DEPENDS ${RTL_3RDPARTY}/sfifo.v
        ${RTL_RASTERIX}/LinearAddressGenerator.v
        ${RTL_FLOAT}/ValueTrack.v
)
add_verilator_test(simulationILI9486 DisplayController8BitILI9486 ${RTL_DISPLAY}/DisplayController8BitILI9486.v)
add_verilator_test(simulationILI9341 DisplayController8BitILI9341 ${RTL_DISPLAY}/DisplayController8BitILI9341.v)
add_verilator_test(attributeInterpolator AttributeInterpolator ${RTL_RASTERIX}/AttributeInterpolator.v)
add_verilator_test(functionInterpolator FunctionInterpolator ${RTL_RASTERIX}/FunctionInterpolator.v)
add_verilator_test(textureSampler TextureSampler ${RTL_RASTERIX}/TextureSampler.v)
add_verilator_test(textureBuffer TextureBuffer ${RTL_RASTERIX}/TextureBuffer.v)
add_verilator_test(textureMMU TextureMMU ${RTL_RASTERIX}/TextureMMU.v)
add_verilator_test(textureReader TextureReader ${RTL_RASTERIX}/TextureReader.v
    ${RTL_FLOAT}/ValueTrack.v
    ${RTL_3RDPARTY}/verilog-axis)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/obj_dir_textureReader/VTextureReader
    APPEND
    DEPENDS
        ${RTL_RASTERIX}/TextureCacheDirectMapped.v
        ${RTL_RASTERIX}/TextureCacheDirectMappedController.v
        ${RTL_RASTERIX}/TextureCacheDirectMappedContext.v
        ${RTL_RASTERIX}/TextureMMU.v
        ${RTL_RASTERIX}/TextureReaderController.v
        ${RTL_RASTERIX}/TextureReaderContext.v
        ${RTL_RASTERIX}/StreamConcatFifo.v
        ${RTL_3RDPARTY}/sfifo.v
        ${RTL_3RDPARTY}/verilog-axis/axis_broadcast.v
)
add_verilator_test(texelColorUnpack TexelColorUnpack ${RTL_RASTERIX}/TexelColorUnpack.v)
add_verilator_test(colorInterpolator ColorInterpolator ${RTL_RASTERIX}/ColorInterpolator.v)
add_verilator_test(texEnv TexEnv ${RTL_RASTERIX}/TexEnv.v)
add_verilator_test(stencilOp StencilOp ${RTL_RASTERIX}/StencilOp.v)
add_verilator_test(memoryReadRequestGenerator MemoryReadRequestGenerator ${RTL_RASTERIX}/MemoryReadRequestGenerator.v)
add_verilator_test(framebufferSerializer FramebufferSerializer ${RTL_RASTERIX}/FramebufferSerializer.v)
add_verilator_test(streamConcatFifo StreamConcatFifo ${RTL_RASTERIX}/StreamConcatFifo.v)
add_verilator_test(framebufferPacker FramebufferPacker ${RTL_RASTERIX}/FramebufferPacker.v
    ${RTL_FLOAT}/ValueTrack.v)
add_verilator_test(scissor Scissor ${RTL_RASTERIX}/Scissor.v)
add_verilator_test(framebufferMMU FramebufferMMU ${RTL_RASTERIX}/FramebufferMMU.v)
add_verilator_test(framebufferClear FramebufferClear ${RTL_RASTERIX}/FramebufferClear.v)
add_verilator_test(streamMux2 StreamMux2 ${RTL_RASTERIX}/StreamMux2.v)
add_verilator_test(framebufferReader FramebufferReader ${RTL_RASTERIX}/FramebufferReader.v 
    ${RTL_3RDPARTY}/verilog-axis)
add_verilator_test(lodCalculator LodCalculator ${RTL_RASTERIX}/LodCalculator.v)
add_verilator_test(attributeInterpolationX AttributeInterpolationX ${RTL_RASTERIX}/AttributeInterpolationX.v)
add_verilator_test(attributePerspectiveCorrectionX AttributePerspectiveCorrectionX ${RTL_RASTERIX}/AttributePerspectiveCorrectionX.v)
add_verilator_test(triangleStreamF2XConverter TriangleStreamF2XConverter ${RTL_RASTERIX}/TriangleStreamF2XConverter.v)
add_verilator_test(shiftRegisterBank ShiftRegisterBank ${RTL_RASTERIX}/ShiftRegisterBank.v)
add_verilator_test(pagedMemoryReader PagedMemoryReader ${RTL_RASTERIX}/PagedMemoryReader.v
    ${RTL_FLOAT}/ValueTrack.v)
add_verilator_test(internalFramebufferCommandHandler InternalFramebufferCommandHandler ${RTL_RASTERIX}/InternalFramebufferCommandHandler.v)
add_verilator_test(axisToAxiAdapter AxisToAxiAdapter ${RTL_RASTERIX}/AxisToAxiAdapter.v)
add_verilator_test(axisToAxiCrossbar AxisToAxiCrossbar ${RTL_RASTERIX}/AxisToAxiCrossbar.v)
add_verilator_test(logicOp LogicOp ${RTL_RASTERIX}/LogicOp.v)
add_verilator_test(coalesceFiFo CoalesceFiFo ${RTL_RASTERIX}/CoalesceFiFo.v
    ${RTL_FLOAT}/ValueTrack.v)
add_verilator_test(coalesceAddrGen CoalesceAddrGen ${RTL_RASTERIX}/CoalesceAddrGen.v)
add_verilator_test(streamSemaphore StreamSemaphore ${RTL_RASTERIX}/StreamSemaphore.v)
add_verilator_test(axiToAvalonBridge AxiToAvalonBridge ${RTL_UTIL}/AxiToAvalonBridge.v)
add_verilator_test(textureReaderController TextureReaderController ${RTL_RASTERIX}/TextureReaderController.v)
add_verilator_test(textureReaderContext TextureReaderContext ${RTL_RASTERIX}/TextureReaderContext.v)
add_verilator_test(textureCacheDirectMappedController TextureCacheDirectMappedController ${RTL_RASTERIX}/TextureCacheDirectMappedController.v)
add_verilator_test(textureCacheDirectMappedContext TextureCacheDirectMappedContext ${RTL_RASTERIX}/TextureCacheDirectMappedContext.v)
add_verilator_test(textureCacheDirectMappedContextEarlyFetch TextureCacheDirectMappedContextEarlyFetch ${CMAKE_CURRENT_SOURCE_DIR}/TextureCacheDirectMappedContextEarlyFetch.v)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/obj_dir_textureCacheDirectMappedContextEarlyFetch/VTextureCacheDirectMappedContextEarlyFetch
    APPEND
    DEPENDS ${RTL_RASTERIX}/TextureCacheDirectMappedContext.v
)
add_verilator_test(textureCacheDirectMapped TextureCacheDirectMapped ${RTL_RASTERIX}/TextureCacheDirectMapped.v
    ${RTL_3RDPARTY})