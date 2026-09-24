cmake_minimum_required(VERSION 3.20)
project(su57_sim CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Optimizacion -----------------------------------------------------------
# -ffast-math reordena operaciones de coma flotante. Es seguro para el render
# y para la aerodinamica, pero NO para el integrador: alli la reproducibilidad
# bit a bit es lo que permite comparar contra Python. Por eso dynamics.cpp se
# compila aparte sin esa bandera (ver mas abajo).
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O3")
if(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64")
  add_compile_options(-mcpu=apple-m1)
endif()

# --- Dependencias -----------------------------------------------------------
find_package(raylib QUIET)
if(NOT raylib_FOUND)
  find_library(RAYLIB_LIB raylib PATHS /opt/homebrew/lib REQUIRED)
  find_path(RAYLIB_INC raylib.h PATHS /opt/homebrew/include REQUIRED)
endif()
find_path(GLM_INC glm/glm.hpp PATHS /opt/homebrew/include REQUIRED)
find_path(EIGEN_INC Eigen/Dense PATHS /opt/homebrew/include/eigen3 REQUIRED)

# --- Nucleo de fisica: biblioteca separada ---------------------------------
# Se compila SIN -ffast-math a proposito. La validacion contra Python exige
# que las mismas entradas den los mismos numeros; con reasociacion agresiva
# de flotantes eso deja de estar garantizado.
add_library(su57_core STATIC
  src/core/atmosphere.cpp
  src/core/logging.cpp
  src/core/world.cpp
  src/core/environment.cpp
  src/core/dynamics.cpp
  src/vehicles/su57_aero.cpp
  src/control/fbw.cpp
)
target_include_directories(su57_core PUBLIC src ${GLM_INC} ${EIGEN_INC})
target_compile_options(su57_core PRIVATE -fno-fast-math)

# --- Ejecutable principal ---------------------------------------------------
file(GLOB_RECURSE APP_SOURCES
  src/main.cpp
  src/view/*.cpp
  src/app/*.cpp
  src/vehicles/su57_mesh.cpp
)
add_executable(su57 ${APP_SOURCES})
target_link_libraries(su57 PRIVATE su57_core)
target_compile_options(su57 PRIVATE -ffast-math)
if(raylib_FOUND)
  target_link_libraries(su57 PRIVATE raylib)
else()
  target_include_directories(su57 PRIVATE ${RAYLIB_INC})
  target_link_libraries(su57 PRIVATE ${RAYLIB_LIB})
endif()
if(APPLE)
  target_link_libraries(su57 PRIVATE
    "-framework IOKit" "-framework Cocoa" "-framework OpenGL")
endif()

# --- Tests de validacion contra Python -------------------------------------
add_executable(su57_tests tests/physics_tests.cpp)
target_link_libraries(su57_tests PRIVATE su57_core)
target_compile_options(su57_tests PRIVATE -fno-fast-math)
enable_testing()
add_test(NAME physics COMMAND su57_tests)
