# su57-sim  ·  Simulador de dinamica de vuelo del Su-57
#
# Base de CMake tomada de https://github.com/meemknight/raylibCmakeSetup
# (raylib 5.0 estatico + Dear ImGui + rlImGui, ya configurados para M1).

cmake_minimum_required(VERSION 3.16...4.3)

set(CMAKE_CXX_STANDARD 17)

#! ! ! ! ! ! !
#set this to ON instead of OFF to ship the game!
#basically this will change the RESOURCES_PATH to be the local path
#! ! ! ! ! ! !
set(PRODUCTION_BUILD OFF CACHE BOOL "Make this a production build" FORCE)
#delete the out folder after changing if visual studio doesn recognize the change!

if(MSVC) 
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Release>:Release>")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/arch:AVX2) #make sure SIMD optimizations take place
endif()

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE) #link time optimization

# Ensure SFML is built as static libraries
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build Raylib as static libraries" FORCE)




project(su57-sim)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)



#Add raylib, and here you would add other libraries if needed!
add_subdirectory(thirdparty/raylib-5.0)
add_subdirectory(thirdparty/imgui-docking)
add_subdirectory(thirdparty/rlImGui)


# MY_SOURCES is defined to be a list of all the source files for my game 
# DON'T ADD THE SOURCES BY HAND, they are already added with this macro
file(GLOB_RECURSE MY_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")


add_executable("${CMAKE_PROJECT_NAME}")

set_property(TARGET "${CMAKE_PROJECT_NAME}" PROPERTY CXX_STANDARD 17)



if(PRODUCTION_BUILD)
	# setup the ASSETS_PATH macro to be in the root folder of your exe
	target_compile_definitions("${CMAKE_PROJECT_NAME}" PUBLIC RESOURCES_PATH="./resources/") 

	# remove the option to debug asserts.
	target_compile_definitions("${CMAKE_PROJECT_NAME}" PUBLIC PRODUCTION_BUILD=1) 

else()
	# This is useful to get an ASSETS_PATH in your IDE during development
	target_compile_definitions("${CMAKE_PROJECT_NAME}" PUBLIC RESOURCES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/resources/")
	target_compile_definitions("${CMAKE_PROJECT_NAME}" PUBLIC PRODUCTION_BUILD=0) 

endif()

target_sources("${CMAKE_PROJECT_NAME}" PRIVATE ${MY_SOURCES} )


if(MSVC) # If using the VS compiler...

	target_compile_definitions("${CMAKE_PROJECT_NAME}" PUBLIC _CRT_SECURE_NO_WARNINGS)


	#YOU CAN REMOVE THE CONSOLE WITH THIS LINE! YOU CAN EVEN DO AN IF PRODUCTION_BUILD TO REMOVE IT ONLY IN PRODUCTION BUILDS
	#set_target_properties("${CMAKE_PROJECT_NAME}" PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup") #no console
	


endif()

target_include_directories("${CMAKE_PROJECT_NAME}" PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/src/"   # rutas de modulo: #include "core/..."
	# La raylib que se enlaza es la 5.0 de thirdparty, no la de Homebrew. Hay
	# que poner su cabecera ANTES de /opt/homebrew/include (que se anade por
	# GLM), o el compilador toma la 6.0 y el binario enlaza la 5.0: dos
	# versiones con la misma API a medias y distinta estructura en memoria.
	"${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/raylib-5.0/src"
)

# --- Dependencias de la migracion ------------------------------------------
# GLM para vectores y cuaterniones, Eigen para resolver I*w_dot = M.
find_path(GLM_INC glm/glm.hpp PATHS /opt/homebrew/include /usr/local/include REQUIRED)
find_path(EIGEN_INC Eigen/Dense PATHS /opt/homebrew/include/eigen3 /usr/local/include/eigen3 REQUIRED)
target_include_directories("${CMAKE_PROJECT_NAME}" PUBLIC ${GLM_INC} ${EIGEN_INC})

# --- Optimizacion -----------------------------------------------------------
if(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64")
	target_compile_options("${CMAKE_PROJECT_NAME}" PRIVATE -mcpu=apple-m1)
endif()

# El nucleo: todo lo que calcula fisica. Ni una linea de estos archivos sabe
# que existe una ventana, y por eso las pruebas pueden enlazarlos solos.
set(SU57_CORE_SOURCES
	${CMAKE_CURRENT_SOURCE_DIR}/src/core/atmosphere.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/core/dynamics.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/core/environment.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/core/logging.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/core/procedural_world.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/core/world.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/control/fbw.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/vehicles/su57_aero.cpp
)

# NOTA SOBRE -ffast-math. Se aplica al render pero NUNCA al nucleo de fisica:
# reordena operaciones de coma flotante y destruye la reproducibilidad bit a
# bit: dos corridas iguales tienen que dar el mismo archivo, o no hay forma
# de saber si un cambio altero la fisica.
set_source_files_properties(${SU57_CORE_SOURCES}
	PROPERTIES COMPILE_OPTIONS "-fno-fast-math")

# --- Pruebas ----------------------------------------------------------------
# Los tests reutilizan los mismos .cpp que el juego, no una copia: si el
# codigo probado no fuera EL MISMO, la prueba no probaria nada.
enable_testing()

foreach(SU57_TEST toolchain physics)
	add_executable(${SU57_TEST}_test
		${CMAKE_CURRENT_SOURCE_DIR}/tests/${SU57_TEST}_tests.cpp
		${SU57_CORE_SOURCES})
	set_property(TARGET ${SU57_TEST}_test PROPERTY CXX_STANDARD 17)
	target_include_directories(${SU57_TEST}_test PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/src/" ${GLM_INC} ${EIGEN_INC})
	target_compile_options(${SU57_TEST}_test PRIVATE -fno-fast-math)
	target_link_libraries(${SU57_TEST}_test PRIVATE raylib_static)
	add_test(NAME ${SU57_TEST} COMMAND ${SU57_TEST}_test)
endforeach()

# El sonido se prueba sin raylib y sin dispositivo: solo la sintesis. Si la
# prueba necesitara la tarjeta, en CI no probaria nada.
add_executable(sound_test
	${CMAKE_CURRENT_SOURCE_DIR}/tests/sound_tests.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/sound/engine.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/sound/rita.cpp)
set_property(TARGET sound_test PROPERTY CXX_STANDARD 17)
target_include_directories(sound_test PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/src/" ${GLM_INC} ${EIGEN_INC})
add_test(NAME sound COMMAND sound_test)

# Banco de escucha: renderiza WAVs para oirlos sin abrir el simulador.
add_executable(sound_render
	${CMAKE_CURRENT_SOURCE_DIR}/tools/render_sounds.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/sound/engine.cpp)
set_property(TARGET sound_render PROPERTY CXX_STANDARD 17)
target_include_directories(sound_render PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/src/")



# Link raylib library statically, Here wou would add other libraries!
target_link_libraries("${CMAKE_PROJECT_NAME}" PRIVATE 
	raylib_static imgui rlimgui
)
