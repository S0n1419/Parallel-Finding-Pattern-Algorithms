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
 
- CMake 3.16 trở lên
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
<<<<<<< HEAD

Sau khi thay đổi mã nguồn, biên dịch lại bằng `cmake --build build-mingw`. Nếu đổi trình biên dịch hoặc generator, hãy cấu hình vào một thư mục build mới vì CMake lưu lựa chọn đó trong cache.

## Thanh vien nhom

- Nghiem Hanh (NghiemHanh061105)
=======
 
Bài tích vô hướng:
 
```powershell
mkdir results -ErrorAction SilentlyContinue
.\build\dot_product.exe <n> <threads> [repeats=5] [csv_path]
```
 
Ví dụ, chạy nhiều số luồng và ghi kết quả ra CSV:
 
```powershell
foreach ($t in 1,2,4,8) { .\build\dot_product.exe 10000000 $t 5 results\dot_product.csv }
```
 
Bài tìm kiếm mẫu: *sẽ bổ sung khi hoàn thành.*
 
Nếu chạy `.exe` báo thiếu `libgomp-1.dll`, thêm `C:\msys64\ucrt64\bin` vào `PATH`.
 
>>>>>>> ba710f6 (Cập nhật cách build)
