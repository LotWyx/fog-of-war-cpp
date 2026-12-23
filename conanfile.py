from conan import ConanFile
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain


class FogOfWarConan(ConanFile):
    name = "fow"
    version = "1.0.0"
    license = "MIT"
    description = "Fog of War system with constexpr visibility masks"
    settings = "os", "compiler", "build_type", "arch"
    default_options = {
        # Нужны только заголовочные части Boost (container_hash).
        "boost/*:header_only": True,
    }
    exports_sources = "CMakeLists.txt", "cmake/*", "include/*", "src/*", "apps/*", "bench/*", "tests/*"

    def requirements(self):
        self.requires("boost/1.86.0")
        self.test_requires("gtest/1.15.0")

    def generate(self):
        CMakeDeps(self).generate()
        tc = CMakeToolchain(self)
        tc.cache_variables["FOW_REQUIRE_BOOST"] = True
        tc.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()
        cmake.test()

    def package(self):
        CMake(self).install()

    def package_info(self):
        self.cpp_info.libs = ["fow"]
        self.cpp_info.defines = ["FOW_HAS_BOOST=1"]
