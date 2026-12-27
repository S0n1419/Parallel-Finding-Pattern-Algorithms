**Các lệnh build**

Phần đầu ghi môi trường nhóm, main kiểm tra `OpenMP`. Phần tìm kiếm xây toàn bộ target rồi gọi CTest. --chunk-size 3 buộc mẫu ab cuối đi qua biên. --batch-chunks 1 buộc reader phải giữ byte nhìn trước. fc.exe /b kiểm cả thứ tự, cú pháp và kết dòng. Chạy lại cần thư mục kết quả mới vì `OutputTransaction` từ chối ghi đè.

**Mã đầy đủ của tệp**

````markdown
# Parallel Finding Pattern Algorithms

Đồ án Lập trình tính toán song song: tích vô hướng (bài chung) và tìm kiếm mẫu trong văn bản lớn (Chủ đề 7). C++17, OpenMP, CMake.

## Môi trường thí nghiệm

Máy chạy chính (dùng cho mọi số liệu chính thức):

| Mục | Giá trị |
|---|---|
| CPU | 12th Gen Intel(R) Core(TM) i5-12500H |
| Số lõi / số luồng | 12 / 16 |
| RAM | 16 GB |
| Hệ điều hành | Windows 11 64-bit |
| Trình biên dịch | g++ (MSYS2 UCRT64) 15.2.0 |
| Chuẩn / cờ tối ưu | C++17, OpenMP |
| CMake | 4.0.2 |


## Cần cài đặt

- CMake 3.20 trở lên
- MSYS2 MinGW-w64 UCRT64 với `g++` và `mingw32-make` (GCC có hỗ trợ OpenMP)
- Thêm CMake và `C:\msys64\ucrt64\bin` vào `PATH`
## Biên dịch

Mở PowerShell tại thư mục gốc của dự án:

```powershell
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build --target main
```

Lệnh cấu hình đầu tiên chỉ cần chạy lần đầu, hoặc khi thêm tệp `.cpp` mới / sửa `CMakeLists.txt`. Sau đó dùng `cmake --build build --target main` để build chương trình `main.exe`. Để build tất cả chương trình, dùng `cmake --build build -j`.

Nếu đổi trình biên dịch hoặc đổi tên thư mục dự án, xóa thư mục build (`Remove-Item -Recurse -Force build`) rồi cấu hình lại.

## Chạy

Kiểm tra nhanh:

```powershell
.\build\main.exe
```

Sau khi thay đổi mã nguồn, biên dịch lại bằng `cmake --build build`. Nếu đổi trình biên dịch hoặc generator, hãy cấu hình vào một thư mục build mới vì CMake lưu lựa chọn đó trong cache.

## Thanh vien nhom

- Nghiem Hanh (NghiemHanh061105)
- Khanh Van
- Thai Son (S0n1419)

## Tìm kiếm mẫu

Dùng PowerShell tại thư mục gốc với MinGW UCRT64 64 bit, OpenMP và CMake 3.20 trở lên.

~~~powershell
cmake -S . -B build-search -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-search -j 4
ctest --test-dir build-search --output-on-failure
.\build-search\psearch.exe --input examples/input.bin -p A --pattern-file examples/patterns.txt --ignore-case --chunk-size 3 --batch-chunks 1 --mode omp --threads 2 --output build-search/demo
fc.exe /b examples\expected.csv build-search\demo\matches.csv
~~~

Mỗi ID có hai kết quả, tại byte 0 và 2. Dùng psearch-seq.exe với --mode seq và bỏ --threads để đo tuần tự.

Xem [kiến trúc và cách đo](docs/SEARCH.md).