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
set(PRODUCTION_BUILD OFF CACHE BOOL "Make this a production build")
#delete the out folder after changing if visual studio doesn recognize the change!

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE) #link time optimization

# Ensure SFML is built as static libraries
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build Raylib as static libraries" FORCE)




project(su57-sim)

# Icono del .exe: un .rc compilado dentro del ejecutable. Hay que pedir el
# lenguaje RC explicitamente; project() sin LANGUAGES no siempre lo activa.
if(WIN32)
	enable_language(RC)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Windows / MSVC ---------------------------------------------------------
# El CRT estatico se fija DESPUES de project(): antes, project() lo reinicia.
# _USE_MATH_DEFINES es obligatorio porque MSVC no define M_PI sin el.
if(MSVC)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
	add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
	add_compile_options(/fp:precise)
	# Sin /arch:AVX2: el simulador no lo necesita y exigirlo dejaria fuera
	# cualquier portatil anterior a Haswell. MSVC ya usa SSE2 en x64.
endif()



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
if(WIN32)
	target_sources("${CMAKE_PROJECT_NAME}" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/icono.rc")
	set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/icono.rc" PROPERTIES
		OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/ui/logo.ico")
endif()


if(MSVC) # If using the VS compiler...

	target_compile_definitions("${CMAKE_PROJECT_NAME}" PUBLIC _CRT_SECURE_NO_WARNINGS)


	#YOU CAN REMOVE THE CONSOLE WITH THIS LINE! YOU CAN EVEN DO AN IF PRODUCTION_BUILD TO REMOVE IT ONLY IN PRODUCTION BUILDS
	#set_target_properties("${CMAKE_PROJECT_NAME}" PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup") #no console

	# En la entrega se quita la consola: el jugador no tiene por que ver una
	# ventana negra detras del simulador. En la compilacion de desarrollo se
	# queda, porque ahi los mensajes de --log y de los avisos sirven.
	if(PRODUCTION_BUILD)
		set_target_properties("${CMAKE_PROJECT_NAME}" PROPERTIES
			LINK_FLAGS "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup")
	endif()
	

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
#
# Se buscan primero las rutas tipicas (Homebrew, /usr/local, vcpkg). Si no
# aparecen, FetchContent las descarga con una version fijada. Asi el mismo
# CMakeLists funciona en macOS, Linux y Windows sin depender de Homebrew.
find_path(GLM_INC glm/glm.hpp
	PATHS /opt/homebrew/include /usr/local/include
	      ${CMAKE_PREFIX_PATH}/include
	      $ENV{VCPKG_ROOT}/installed/$ENV{VCPKG_TARGET_TRIPLET}/include
	DOC "GLM headers")
find_path(EIGEN_INC Eigen/Dense
	PATHS /opt/homebrew/include/eigen3 /usr/local/include/eigen3
	      /usr/include/eigen3
	      ${CMAKE_PREFIX_PATH}/include/eigen3
	      $ENV{VCPKG_ROOT}/installed/$ENV{VCPKG_TARGET_TRIPLET}/include/eigen3
	DOC "Eigen headers")

if(NOT GLM_INC OR NOT EIGEN_INC)
	include(FetchContent)
	# GLM y Eigen son SOLO CABECERAS. Si se añaden con add_subdirectory, CMake
	# configura tambien sus pruebas, demos y backends (Eigen llega a buscar
	# CUDA, Qt y Boost), y en Windows eso termina en un add_custom_target que
	# falla. SOURCE_SUBDIR apuntando a una carpeta inexistente descarga el
	# codigo pero no lo configura: solo se usa su carpeta de cabeceras.
	if(NOT GLM_INC)
		FetchContent_Declare(glm
			GIT_REPOSITORY https://github.com/g-truc/glm.git
			GIT_TAG 1.0.1
			SOURCE_SUBDIR "cmake/sin-cmakelists")
		FetchContent_MakeAvailable(glm)
		set(GLM_INC "${glm_SOURCE_DIR}")
	endif()
	if(NOT EIGEN_INC)
		FetchContent_Declare(eigen
			GIT_REPOSITORY https://gitlab.com/libeigen/eigen.git
			GIT_TAG 3.4.0
			SOURCE_SUBDIR "cmake/sin-cmakelists")
		FetchContent_MakeAvailable(eigen)
		set(EIGEN_INC "${eigen_SOURCE_DIR}")
	endif()
endif()

message(STATUS "GLM:   ${GLM_INC}")
message(STATUS "Eigen: ${EIGEN_INC}")
target_include_directories("${CMAKE_PROJECT_NAME}" PUBLIC ${GLM_INC} ${EIGEN_INC})

# --- Optimizacion -----------------------------------------------------------
# -mcpu=apple-m1 solo vale para arm64: en un binario universal (arm64 +
# x86_64) el compilador lo rechaza al compilar la mitad Intel.
if(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64" AND NOT CMAKE_OSX_ARCHITECTURES MATCHES ";")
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
if(NOT MSVC)
	set_source_files_properties(${SU57_CORE_SOURCES}
		PROPERTIES COMPILE_OPTIONS "-fno-fast-math")
endif()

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
	if(NOT MSVC)
		target_compile_options(${SU57_TEST}_test PRIVATE -fno-fast-math)
	endif()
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

# Mandos: la tabla de perfiles se prueba sin mando, sin ventana y sin raylib.
# Lo que se fija por escrito es donde cae cada boton y cada eje en macOS y en
# Windows, porque un mapeo mal escrito no falla de forma visible: o GLFW lo
# rechaza entero y el mando queda mudo, o lo acepta y el avion responde a los
# controles equivocados.
add_executable(mandos_test
	${CMAKE_CURRENT_SOURCE_DIR}/tests/mandos_tests.cpp)
set_property(TARGET mandos_test PROPERTY CXX_STANDARD 17)
target_include_directories(mandos_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/")
add_test(NAME mandos COMMAND mandos_test)

# Red: dos sesiones UDP reales en loopback. Sin ventana, sin GPU y sin audio.
# Es lo unico que puede demostrar que el descubrimiento, la interpolacion y
# la entrega de eventos funcionan sin tener dos maquinas delante.
add_executable(net_test
	${CMAKE_CURRENT_SOURCE_DIR}/tests/net_tests.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/net/net.cpp)
set_property(TARGET net_test PROPERTY CXX_STANDARD 17)
target_include_directories(net_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/"
	${GLM_INC} ${EIGEN_INC})
if(WIN32)
	target_link_libraries(net_test PRIVATE ws2_32)
endif()
add_test(NAME net COMMAND net_test)

# Integracion: dos simuladores completos (sin ventana) jugando un duelo por
# UDP. Es la prueba que de verdad importa: la red sola puede estar bien y el
# juego no enterarse.
file(GLOB_RECURSE MP_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM MP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
add_executable(mp_test
	${CMAKE_CURRENT_SOURCE_DIR}/tests/mp_tests.cpp
	${MP_SOURCES})
set_property(TARGET mp_test PROPERTY CXX_STANDARD 17)
target_include_directories(mp_test PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/src/"
	"${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/raylib-5.0/src"
	${GLM_INC} ${EIGEN_INC})
# Mismo RESOURCES_PATH que el juego: la busqueda de mallas lo usa.
target_compile_definitions(mp_test PRIVATE
	RESOURCES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/resources/"
	PRODUCTION_BUILD=0)
if(MSVC)
	target_compile_definitions(mp_test PRIVATE _USE_MATH_DEFINES NOMINMAX
		_CRT_SECURE_NO_WARNINGS)
endif()
if(NOT MSVC)
	target_compile_options(mp_test PRIVATE -fno-fast-math)
endif()
target_link_libraries(mp_test PRIVATE raylib_static imgui rlimgui)
if(WIN32)
	target_link_libraries(mp_test PRIVATE ws2_32)
endif()
add_test(NAME multijugador COMMAND mp_test)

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

# --- Red multijugador -------------------------------------------------------
# UDP con sockets del sistema: Winsock en Windows, BSD en macOS/Linux. En
# Windows hace falta enlazar ws2_32 o el enlazador no encuentra sendto.
if(WIN32)
	target_link_libraries("${CMAKE_PROJECT_NAME}" PRIVATE ws2_32)
endif()
