# Các test đều giữ điều kiện kiểm tra trong bản Release (không dựa vào assert).
function(ps_test executable linked_library)
  add_executable(${executable} ${executable}.cpp)
  target_link_libraries(${executable} PRIVATE ${linked_library})
endfunction()

ps_test(test_contract_seq psearch_data)
add_test(NAME seq.contract COMMAND test_contract_seq)
if(PSEARCH_OPENMP)
  ps_test(test_data psearch_data)
  target_link_libraries(test_data PRIVATE OpenMP::OpenMP_CXX)
  add_test(NAME data.concurrent COMMAND test_data)
endif()

# Không mở đội luồng rất lớn cho tệp thử chỉ chứa vài byte trên máy nhiều nhân.
get_property(ps_tests DIRECTORY PROPERTY TESTS)
set_tests_properties(${ps_tests} PROPERTIES ENVIRONMENT
  "OMP_THREAD_LIMIT=4;OMP_WAIT_POLICY=PASSIVE;PYTHONUTF8=1;PYTHONDONTWRITEBYTECODE=1;MPLBACKEND=Agg")
add_executable(test_io test_io.cpp)
target_link_libraries(test_io PRIVATE psearch_core)
add_test(NAME seq.io COMMAND test_io)