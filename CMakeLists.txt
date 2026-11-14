cmake_minimum_required(VERSION 3.10)
project(CGProject C CXX)

# Enable C and C++ languages
enable_language(C)
enable_language(CXX)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_BUILD_TYPE Release)


# Platform-specific settings
if(WIN32)
    # Windows specific configurations

    # Set paths to libraries (modify these based on your SDK and library installation)
    set(GLFW "C:/VulkanSDK/libs/glfw-3.4.bin.WIN64")
    set(GLM "C:/VulkanSDK/libs/glm")
    set(GLSLANG_VALIDATOR "C:/VulkanSDK/1.4.304.0/Bin/glslangValidator.exe")


    # List of directories to add to the include path
    list(APPEND INCLUDE_DIRS
            "${GLFW}/include"
            ${GLM}
            headers
            external/bullet3/src
    )

    # List of libraries to link to the executable
    list(APPEND LINK_LIBS
            "${GLFW}/lib-mingw-w64/libglfw3.a"
            BulletDynamics
            BulletCollision
            LinearMath
    )
    file(GLOB_RECURSE SOURCES src/*.cpp)
    file(GLOB_RECURSE HEADERS include/*.h include/*.hpp)

    # === Add Bullet ===
    add_subdirectory(external/bullet3)

    add_executable(${PROJECT_NAME} ${SOURCES} ${HEADERS})

    # GLM configuration, identical for every source file (see the note in include/modules/Starter.hpp)
    target_compile_definitions(${PROJECT_NAME} PRIVATE GLM_FORCE_RADIANS GLM_FORCE_DEFAULT_ALIGNED_GENTYPES GLM_ENABLE_EXPERIMENTAL)

    find_package(Vulkan REQUIRED)

    foreach(dir IN LISTS Vulkan_INCLUDE_DIR INCLUDE_DIRS)
        target_include_directories(${PROJECT_NAME} PUBLIC ${dir})
    endforeach()

    foreach(lib IN LISTS Vulkan_LIBRARIES LINK_LIBS)
        target_link_libraries(${PROJECT_NAME} ${lib})
    endforeach()

    # std::thread is used to decode the textures in parallel
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} Threads::Threads)

    target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/include)

    # === Shader Compilation ===
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/shaders)
    file(GLOB GLSL_SOURCE_FILES "${CMAKE_SOURCE_DIR}/shaders/*.vert" "${CMAKE_SOURCE_DIR}/shaders/*.frag")

    set(SPIRV_BINARY_FILES "")
    foreach(GLSL ${GLSL_SOURCE_FILES})
        get_filename_component(FILE_NAME ${GLSL} NAME)
        set(SPV_FILE ${CMAKE_BINARY_DIR}/shaders/${FILE_NAME}.spv)

        add_custom_command(
                OUTPUT ${SPV_FILE}
                COMMAND ${GLSLANG_VALIDATOR} -V ${GLSL} -o ${SPV_FILE}
                DEPENDS ${GLSL} ${CMAKE_SOURCE_DIR}/shaders/common.glsl
                COMMENT "Compiling shader: ${GLSL}"
                VERBATIM
        )

        list(APPEND SPIRV_BINARY_FILES ${SPV_FILE})
    endforeach()

    add_custom_target(Shaders DEPENDS ${SPIRV_BINARY_FILES})
    add_dependencies(${PROJECT_NAME} Shaders)

    file(GLOB SHADER_SPV_FILES "${CMAKE_SOURCE_DIR}/shaders/*.spv")
    file(COPY ${SHADER_SPV_FILES} DESTINATION ${CMAKE_BINARY_DIR}/shaders)
    file(COPY ${CMAKE_SOURCE_DIR}/assets/textures DESTINATION ${CMAKE_BINARY_DIR}/assets)
    file(COPY ${CMAKE_SOURCE_DIR}/assets/models DESTINATION ${CMAKE_BINARY_DIR}/assets)
    configure_file(${CMAKE_SOURCE_DIR}/assets/scene.json ${CMAKE_BINARY_DIR}/assets/scene.json COPYONLY)
    configure_file(${CMAKE_SOURCE_DIR}/assets/scene_reduced.json ${CMAKE_BINARY_DIR}/assets/scene_reduced.json COPYONLY)

elseif(UNIX AND NOT APPLE)
    file(GLOB_RECURSE SOURCES src/*.cpp)
    file(GLOB_RECURSE HEADERS include/*.h include/*.hpp)

    # === Add Bullet (only the core libs, skip demos/tests/extras) ===
    set(BUILD_BULLET2_DEMOS OFF CACHE BOOL "" FORCE)
    set(BUILD_CPU_DEMOS OFF CACHE BOOL "" FORCE)
    set(BUILD_OPENGL3_DEMOS OFF CACHE BOOL "" FORCE)
    set(BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
    set(BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
    set(BUILD_PYBULLET OFF CACHE BOOL "" FORCE)
    add_subdirectory(external/bullet3)

    list(APPEND INCLUDE_DIRS external/bullet3/src)
    list(APPEND LINK_LIBS BulletDynamics BulletCollision LinearMath)

    add_executable(${PROJECT_NAME} ${SOURCES} ${HEADERS})

    # GLM configuration, identical for every source file (see the note in include/modules/Starter.hpp)
    target_compile_definitions(${PROJECT_NAME} PRIVATE GLM_FORCE_RADIANS GLM_FORCE_DEFAULT_ALIGNED_GENTYPES GLM_ENABLE_EXPERIMENTAL)

    find_package(Vulkan REQUIRED)
    find_package(glfw3 REQUIRED)


    find_package(glm REQUIRED)
    target_include_directories(${PROJECT_NAME} PRIVATE ${GLM_INCLUDE_DIRS})

    target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/include)
    target_link_libraries(${PROJECT_NAME} Vulkan::Vulkan glfw)

    foreach(dir IN LISTS Vulkan_INCLUDE_DIR INCLUDE_DIRS)
        target_include_directories(${PROJECT_NAME} PUBLIC ${dir})
    endforeach()

    foreach(lib IN LISTS Vulkan_LIBRARIES LINK_LIBS)
        target_link_libraries(${PROJECT_NAME} ${lib})
    endforeach()

    # std::thread is used to decode the textures in parallel
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} Threads::Threads)

    target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/include)

    # === Shader Compilation ===
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/shaders)
    file(GLOB GLSL_SOURCE_FILES "${CMAKE_SOURCE_DIR}/shaders/*.vert" "${CMAKE_SOURCE_DIR}/shaders/*.frag")

    set(SPIRV_BINARY_FILES "")
    foreach(GLSL ${GLSL_SOURCE_FILES})
        get_filename_component(FILE_NAME ${GLSL} NAME)
        set(SPV_FILE ${CMAKE_BINARY_DIR}/shaders/${FILE_NAME}.spv)

        add_custom_command(
                OUTPUT ${SPV_FILE}
                COMMAND glslangValidator -V ${GLSL} -o ${SPV_FILE}
                DEPENDS ${GLSL} ${CMAKE_SOURCE_DIR}/shaders/common.glsl
                COMMENT "Compiling shader: ${GLSL}"
                VERBATIM
        )

        list(APPEND SPIRV_BINARY_FILES ${SPV_FILE})
    endforeach()

    add_custom_target(Shaders DEPENDS ${SPIRV_BINARY_FILES})
    add_dependencies(${PROJECT_NAME} Shaders)

    file(GLOB SHADER_SPV_FILES "${CMAKE_SOURCE_DIR}/shaders/*.spv")
    file(COPY ${SHADER_SPV_FILES} DESTINATION ${CMAKE_BINARY_DIR}/shaders)
    file(COPY ${CMAKE_SOURCE_DIR}/assets/textures DESTINATION ${CMAKE_BINARY_DIR}/assets)

    file(COPY ${CMAKE_SOURCE_DIR}/assets/models DESTINATION ${CMAKE_BINARY_DIR}/assets)
    configure_file(${CMAKE_SOURCE_DIR}/assets/scene.json ${CMAKE_BINARY_DIR}/assets/scene.json COPYONLY)
    configure_file(${CMAKE_SOURCE_DIR}/assets/scene_reduced.json ${CMAKE_BINARY_DIR}/assets/scene_reduced.json COPYONLY)
else()
    message(FATAL_ERROR "Unsupported platform: ${CMAKE_SYSTEM_NAME}")
endif()

