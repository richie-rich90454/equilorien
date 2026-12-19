# Vendored SQLite amalgamation (3.55.0). Defined as a static library so the
# Persistence module links it privately.
add_library(sqlite3 STATIC
    sqlite3.c
    sqlite3.h
)

target_include_directories(sqlite3 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(sqlite3 PUBLIC
    SQLITE_THREADSAFE=1          # one connection per thread; no global misuse
    SQLITE_ENABLE_FTS5
    SQLITE_ENABLE_JSON1          # JSON1 is built in since 3.38; kept explicit
    SQLITE_DQS=0                # no double-quoted string literals
    SQLITE_DEFAULT_FOREIGN_KEYS=1
)

find_package(Threads REQUIRED)
target_link_libraries(sqlite3 PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

if(MSVC)
    target_compile_options(sqlite3 PRIVATE /w)
else()
    target_compile_options(sqlite3 PRIVATE -w)
endif()
