add_executable(RemoteDeskServer main.cpp ../RemoteDeskProtocol.h)
target_compile_features(RemoteDeskServer PRIVATE cxx_std_20)
target_compile_options(RemoteDeskServer PRIVATE /utf-8)
target_link_libraries(RemoteDeskServer PRIVATE ws2_32)
