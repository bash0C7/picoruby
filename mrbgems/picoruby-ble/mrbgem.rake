MRuby::Gem::Specification.new('picoruby-ble') do |spec|
  spec.license = 'MIT'
  spec.author  = 'HASUMI Hitoshi'
  spec.summary = 'BLE class'
  spec.add_dependency 'picoruby-cyw43' if %w(pico_w pico2_w).include?(ENV['PICORB_BOARD'])
  spec.add_dependency 'picoruby-mbedtls'
  spec.add_dependency 'picoruby-machine'
  spec.add_dependency 'mruby-task' if build.picoruby?

  # Apple/Darwin (CoreBluetooth) host port. Unlike rp2040/esp32 (whose port .c
  # are compiled by R2P2's CMake / ESP-IDF), the host build has no external
  # harness, so the gem compiles ports/darwin/*.c itself when targeting Darwin.
  if build.darwin?
    # The port's own CoreBluetooth Swift backend: build to a dynamic library and
    # emit a C header for the port C to call.
    # PICORB_PLATFORM_DARWIN (matches build.darwin? predicate + other gems' platform
    # gating) gates the shared src/mruby/ble.c mrb_event_popped FIFO drain.
    spec.cc.defines << 'PICORB_PLATFORM_DARWIN'

    ext_dir = "#{dir}/ports/darwin/ext"
    header  = "#{ext_dir}/PicoBLEDarwin-Swift.h"
    # Build the dynamic library and emit a C header for the port C to include.
    system("swift", "build", "-c", "release", "--package-path", ext_dir,
           "--product", "PicoBLEDarwin",
           "-Xswiftc", "-emit-clang-header-path", "-Xswiftc", header) or
      raise "swift build (PicoBLEDarwin) failed"
    # The swiftbuild backend (SwiftPM default since Swift 6.4) ignores
    # -emit-clang-header-path and writes the header under .build/out.
    generated = Dir.glob("#{ext_dir}/.build/out/**/GeneratedModuleMaps/PicoBLEDarwin-Swift.h").first
    FileUtils.cp(generated, header) if generated
    File.exist?(header) or raise "swift build (PicoBLEDarwin) produced no PicoBLEDarwin-Swift.h"
    spec.cc.include_paths << ext_dir

    lib_dir = "#{ext_dir}/.build/release"
    build.linker.flags     << "-L#{lib_dir}"
    build.linker.libraries << "PicoBLEDarwin"
    build.linker.flags     << "-Wl,-rpath,#{lib_dir}"

    spec.objs += Dir.glob("#{dir}/ports/darwin/*.c").map do |f|
      f.relative_path_from(dir).pathmap("#{build_dir}/%X.o")
    end
  end
end
