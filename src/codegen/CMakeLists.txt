add_library(topc_codegen)
target_sources(
  topc_codegen
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenContext.h
          ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenVisitor.h
          ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenVisitor.cpp
          ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenSOP.cpp
          ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenerator.h
          ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenerator.cpp
          ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenFunctions.cpp)
target_include_directories(
  topc_codegen
  PRIVATE ${CMAKE_SOURCE_DIR}/src/error
          ${CMAKE_SOURCE_DIR}/src/frontend/ast
          ${CMAKE_SOURCE_DIR}/src/frontend/ast/treetypes
          ${CMAKE_SOURCE_DIR}/src/semantic
          ${CMAKE_SOURCE_DIR}/src/semantic/ownership
          ${CMAKE_SOURCE_DIR}/src/semantic/optfacts
          ${CMAKE_SOURCE_DIR}/src/semantic/symboltable
          ${CMAKE_SOURCE_DIR}/src/semantic/cfa
          ${CMAKE_SOURCE_DIR}/src/semantic/solver/cubic
          ${CMAKE_SOURCE_DIR}/src/semantic/types
          ${CMAKE_SOURCE_DIR}/src/semantic/types/concrete
          ${CMAKE_SOURCE_DIR}/src/semantic/types/constraints
          ${CMAKE_SOURCE_DIR}/src/semantic/types/solver
          ${CMAKE_SOURCE_DIR}/src/semantic/solver/term
          ${CMAKE_SOURCE_DIR}/src/semantic/weeding)
llvm_map_components_to_libnames(llvm_libs Support Core Passes)
target_link_libraries(topc_codegen PRIVATE ${llvm_libs} semantic error
                                           coverage_config loguru)
# set C++ definition build flag
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_definitions(-DTOPC_DEBUG)
else ()
    add_definitions(-DTOPC_RELEASE)
endif ()