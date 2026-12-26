# VTK with only the modules of the 3D view. The vcpkg port builds far more and needs dozens of
# other libraries. Qt is not used here: the app copies VTK's image into a window of its own.
# Only the release libraries are built; the app leaves the 3D view out of a Debug build.
set(VCPKG_BUILD_TYPE release)
vcpkg_download_distfile(ARCHIVE
    URLS "https://www.vtk.org/files/release/9.7/VTK-${VERSION}.tar.gz"
    FILENAME "VTK-${VERSION}.tar.gz"
    SHA512 4bd45c1818ba6b712690aec6dea5d09a66032302ade708cedcac11a79eac4ed74db313038e22518165e868e1502588f91db956d08e63563cde36e6af4431d9ad
)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}")

set(VCPKG_POLICY_SKIP_ABSOLUTE_PATHS_CHECK enabled)

set(modules "")
foreach(module IN ITEMS FiltersCore FiltersFlowPaths FiltersSources RenderingOpenGL2)
    list(APPEND modules "-DVTK_MODULE_ENABLE_VTK_${module}=YES")
endforeach()

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DVTK_BUILD_ALL_MODULES=OFF
        -DVTK_BUILD_TESTING=OFF
        -DVTK_BUILD_EXAMPLES=OFF
        -DVTK_ENABLE_WRAPPING=OFF
        -DVTK_ENABLE_REMOTE_MODULES=OFF
        -DVTK_GROUP_ENABLE_Imaging=DONT_WANT
        -DVTK_GROUP_ENABLE_MPI=DONT_WANT
        -DVTK_GROUP_ENABLE_Qt=DONT_WANT
        -DVTK_GROUP_ENABLE_Rendering=DONT_WANT
        -DVTK_GROUP_ENABLE_StandAlone=DONT_WANT
        -DVTK_GROUP_ENABLE_Views=DONT_WANT
        -DVTK_GROUP_ENABLE_Web=DONT_WANT
        -DVTK_VERSIONED_INSTALL=OFF
        ${modules}
)

vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/vtk)

# VTK's CMake files refer to these two, so they have to stay. Not every system gets both.
set(tools "")
foreach(tool IN ITEMS vtkProbeOpenGLVersion vtkTestOpenGLVersion)
    if(EXISTS "${CURRENT_PACKAGES_DIR}/bin/${tool}${VCPKG_TARGET_EXECUTABLE_SUFFIX}")
        list(APPEND tools ${tool})
    endif()
endforeach()
if(tools)
    vcpkg_copy_tools(TOOL_NAMES ${tools} AUTO_CLEAN)
endif()

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/Copyright.txt")
