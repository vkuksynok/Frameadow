# Makes the package for the Microsoft Store out of dist\. Started by "build.cmd msix".
cmake_minimum_required(VERSION 3.21)

get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(work "${root}/build/msix")
if(NOT EXISTS "${root}/dist/Frameadow.exe")
    message(FATAL_ERROR "dist\\Frameadow.exe is missing. Run build.cmd msix.")
endif()

# The Store keeps the fourth number for itself: it has to be 0.
file(STRINGS "${root}/CMakeLists.txt" project REGEX "^project\\(Frameadow VERSION ")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" VERSION "${project}")
if(NOT VERSION)
    message(FATAL_ERROR "The version in CMakeLists.txt was not found.")
endif()
string(APPEND VERSION ".0")

cmake_host_system_information(RESULT kits QUERY WINDOWS_REGISTRY
    "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE KitsRoot10 VIEW BOTH)
file(TO_CMAKE_PATH "${kits}" kits)
file(GLOB tools "${kits}/bin/10.*/x64/makeappx.exe")
list(SORT tools COMPARE NATURAL ORDER DESCENDING)
list(POP_FRONT tools makeappx)
if(NOT makeappx)
    message(FATAL_ERROR "makeappx.exe was not found. The Windows SDK is needed.")
endif()
get_filename_component(sdk "${makeappx}" DIRECTORY)

function(run)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${output}")
    endif()
endfunction()

file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")

# The index tells Windows which icon belongs to which scale, and holds the texts of the manifest in all languages.
# It is made in a folder of its own: otherwise every file of the program would be listed in it.
set(index "${work}/index")
file(COPY "${root}/store/logos/package/Assets" "${CMAKE_CURRENT_LIST_DIR}/Strings" DESTINATION "${index}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/AppxManifest.xml" "${index}/AppxManifest.xml" @ONLY)
run("${sdk}/makepri.exe" createconfig /cf "${work}/priconfig.xml" /dq en-US /pv 10.0.0 /o)
# Without this part everything goes into one file. The others would only be read from separate resource packages.
file(READ "${work}/priconfig.xml" config)
string(REGEX REPLACE "<packaging>.*</packaging>" "" config "${config}")
file(WRITE "${work}/priconfig.xml" "${config}")
run("${sdk}/makepri.exe" new /pr "${index}" /cf "${work}/priconfig.xml" /mn "${index}/AppxManifest.xml"
    /of "${work}/resources.pri" /o)

set(layout "${work}/layout")
file(COPY "${root}/dist/" DESTINATION "${layout}")
file(COPY "${index}/Assets" "${index}/AppxManifest.xml" "${work}/resources.pri" DESTINATION "${layout}")

set(package "${root}/store/Frameadow_${VERSION}_x64.msix")
run("${makeappx}" pack /d "${layout}" /p "${package}" /o)
file(SIZE "${package}" size)
math(EXPR size "${size} / 1048576")
file(TO_NATIVE_PATH "${package}" shown)
message("Package: ${shown}, ${size} MB")
