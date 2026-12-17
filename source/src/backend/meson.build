srcs += [
  files(
    'dummy/dummy.c',
    'backend.c',
    'backend_common.c',
    'driver.c',
  ),
]
subdir('xrender')

if get_option('opengl')
  subdir('gl')
endif
