# Bundles a complete CPython runtime next to MawGram so the built-in
# tg-ws-proxy Python process works on machines without Python installed.
# Invoked from Telegram/CMakeLists.txt POST_BUILD:
#   cmake -DPY_BASE=<base_prefix> -DPY_OUT=<output>/python
#         -DSOURCE_DIR=<Telegram/SourceFiles> -P BundlePython.cmake

if (NOT PY_BASE OR NOT PY_OUT OR NOT SOURCE_DIR)
    message(FATAL_ERROR "BundlePython.cmake: PY_BASE, PY_OUT and SOURCE_DIR are required")
endif()

file(TO_CMAKE_PATH "${PY_BASE}" PY_BASE)
file(TO_CMAKE_PATH "${PY_OUT}" PY_OUT)

set(marker "${PY_OUT}/.mawgram_python_bundle")
set(stamp "${PY_BASE}|v1")
set(need_copy TRUE)
if (EXISTS "${marker}" AND EXISTS "${PY_OUT}/Lib/os.py")
    file(READ "${marker}" old_stamp)
    if ("${old_stamp}" STREQUAL "${stamp}")
        set(need_copy FALSE)
    endif()
endif()

if (need_copy)
    message(STATUS "MawGram: bundling Python runtime from ${PY_BASE} to ${PY_OUT}")
    file(MAKE_DIRECTORY "${PY_OUT}")
    # Root runtime binaries (interpreter, core DLLs, VC runtime).
    foreach (pattern "python*.exe" "python*.dll" "vcruntime*.dll")
        file(GLOB _files "${PY_BASE}/${pattern}")
        foreach (_f ${_files})
            file(COPY "${_f}" DESTINATION "${PY_OUT}")
        endforeach()
    endforeach()
    if (EXISTS "${PY_BASE}/DLLs")
        file(COPY "${PY_BASE}/DLLs/" DESTINATION "${PY_OUT}/DLLs"
            PATTERN "__pycache__" EXCLUDE
            PATTERN "*.pdb" EXCLUDE)
    endif()
    if (EXISTS "${PY_BASE}/Lib")
        file(COPY "${PY_BASE}/Lib/" DESTINATION "${PY_OUT}/Lib"
            PATTERN "site-packages" EXCLUDE
            PATTERN "__pycache__" EXCLUDE
            PATTERN "*.pyc" EXCLUDE
            PATTERN "test" EXCLUDE
            PATTERN "tests" EXCLUDE
            PATTERN "idlelib" EXCLUDE
            PATTERN "tkinter" EXCLUDE
            PATTERN "turtledemo" EXCLUDE
            PATTERN "ensurepip" EXCLUDE)
    endif()
    file(WRITE "${marker}" "${stamp}")
else()
    message(STATUS "MawGram: Python runtime already bundled in ${PY_OUT}")
endif()

# Proxy script and vendored Python dependencies are refreshed on every build.
file(COPY "${SOURCE_DIR}/extera/tgws/" DESTINATION "${PY_OUT}/tgws"
    PATTERN "__pycache__" EXCLUDE
    PATTERN "*.pyc" EXCLUDE)
file(MAKE_DIRECTORY "${PY_OUT}/Lib/site-packages")
file(COPY "${SOURCE_DIR}/extera/python/tgws_lib/" DESTINATION "${PY_OUT}/Lib/site-packages"
    PATTERN "__pycache__" EXCLUDE
    PATTERN "*.pyc" EXCLUDE)
