project('@PROJECT_NAME@', 'c', 'cython',
  version: '0.1.0',
  default_options: ['c_std=c17', 'warning_level=1'])

# Cython turns main.pyx into C; --embed adds a main() that starts Python and runs the module.
# NativeForge installs Python, Meson and Cython on the first build. On a desktop:
#   pip install meson cython && meson setup build && meson compile -C build && ./build/mandelbrot
py = import('python').find_installation(pure: false)
m = meson.get_compiler('c').find_library('m', required: false)

executable('mandelbrot',
  'src/main.pyx', 'src/stats.c',
  include_directories: include_directories('src'),
  dependencies: [py.dependency(embed: true), m],
  cython_args: ['--embed', '-X', 'language_level=3'],
)
