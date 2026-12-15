cmake_minimum_required(VERSION 3.10)
project(rest_c_server VERSION 1.0)

# ----------------------------------------------------------------------------
# Стандарт C++17 (нужен для inline-переменных и structured bindings)
# ----------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ----------------------------------------------------------------------------
# Собираем все .cpp и .hpp файлы проекта
# ----------------------------------------------------------------------------
file(GLOB_RECURSE SOURCES "main.cpp" "src/**/*.hpp" "src/**/*.cpp")
add_executable(rest_server ${SOURCES})

# ----------------------------------------------------------------------------
# Многопоточность (используется httplib.h)
# ----------------------------------------------------------------------------
find_package(Threads REQUIRED)
target_link_libraries(rest_server PRIVATE Threads::Threads)

# ----------------------------------------------------------------------------
# Платформенные зависимости
# ----------------------------------------------------------------------------
if(WIN32)
    # Windows: сокеты линкуются отдельно
    target_link_libraries(rest_server PRIVATE ws2_32)
else()
    # Linux / macOS: системная SQLite
    find_package(SQLite3 REQUIRED)
    target_link_libraries(rest_server PRIVATE SQLite3::SQLite3)
# ----------------------------------------------------------------------------
# Модульные тесты индивидуального модуля (без запуска сервера)
# ----------------------------------------------------------------------------
add_executable(test_variant_mine tests/test_variant_mine.cpp)

# Чтобы #include "../src/..." работал независимо от каталога сборки
target_include_directories(test_variant_mine PRIVATE ${CMAKE_SOURCE_DIR})

# Автозапуск тестов сразу после сборки
add_custom_command(TARGET test_variant_mine POST_BUILD
    COMMAND $<TARGET_FILE:test_variant_mine>
    COMMENT "Running variant_mine unit tests..."
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Опционально: регистрация в CTest (можно запускать отдельно через ctest)
enable_testing()
add_test(NAME variant_mine_unit COMMAND test_variant_mine)
endif()