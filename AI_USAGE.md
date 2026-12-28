## Thành viên: Vân (vanartkh)

### 1. Thông tin chung

- **Công cụ review:** Google Gemini.
- **Mục đích:** Phân tích thiết kế, rà soát mã nguồn, phát hiện lỗi và đánh giá bộ kiểm thử.
- **Repository:** S0n1419/Parallel-Finding-Pattern-Algorithms.
- **Môi trường:** Windows, VS Code, MSYS2 UCRT64, C++17, CMake, OpenMP, Python.

### 2. Nhật ký sử dụng AI và thực hiện công việc

#### 2.1. Cấu hình dự án (Bước 01)

- **Thời gian:** 17/12/2026.
- **Tóm tắt yêu cầu:** Phân tích cấu trúc dự án, kiểm tra cấu hình CMake, cách tổ chức target và thư viện theo tài liệu thiết kế.
- **Kết quả:** Hoàn thiện cấu hình build, thiết lập chuẩn C++17 và chuẩn bị các target phục vụ tìm kiếm mẫu.
- **Kiểm chứng:** Đối chiếu với tài liệu thiết kế, kiểm tra build và CTest trên Windows.
- **Git:**
  - Branch: `feature/data`
  - Commit: `6c31bde`
  - Message: `build: prepare CMake targets for pattern search`
  - Commit time: 17/12/2026, 21:05:26.

#### 2.2. Quản lý bộ nhớ và kiểm tra tràn số (Bước 02)

- **Thời gian:** 17/12/2026.
- **Tóm tắt yêu cầu:** Phân tích cơ chế BudgetResource, PMR, RAII, giới hạn bộ nhớ và các phép toán kiểm tra tràn số.
- **Kết quả:** Hoàn thiện cơ chế theo dõi bộ nhớ hiện tại, bộ nhớ đỉnh, kiểm soát cấp phát và xử lý ngoại lệ.
- **Kiểm chứng:** Đối chiếu mã nguồn với thiết kế, kiểm tra build và CTest.
- **Git:**
  - Branch: `feature/data`
  - Commit: `9650d00`
  - Message: `feat: track memory usage and checked arithmetic`
  - Commit time: 17/12/2026, 22:27:47.

#### 2.3. Xử lý tham số dòng lệnh (Bước 05)

- **Thời gian:** 19/12/2026.
- **Tóm tắt prompt:** Review bộ phân tích CLI theo đặc tả; kiểm tra tham số thiếu, sai định dạng, xung đột tùy chọn, giới hạn bộ nhớ và tràn số.
- **Kết quả:** Rà soát logic xử lý tham số, các chế độ thực thi và trường hợp đầu vào không hợp lệ.
- **Kiểm chứng:** Kiểm thử bổ sung đạt 72/72 ca trên mỗi cấu hình OpenMP ON/OFF.
- **Git:**
  - Branch: `feature/pattern-input`
  - Commit: `f68abe7`
  - Message: `feat: parse search options and memory limits`
  - Commit time: 19/12/2026, 19:16:47.

#### 2.4. Đọc và chuẩn hóa tập mẫu (Bước 06)

- **Thời gian:** 19/12/2026.
- **Tóm tắt prompt:** Review chức năng đọc mẫu từ CLI và tệp; kiểm tra UTF-8, BOM, CRLF, mẫu trùng, giới hạn độ dài và số lượng mẫu.
- **Kết quả:** Rà soát cơ chế chuẩn hóa, loại bỏ mẫu trùng, giữ ánh xạ ID ban đầu và quản lý bộ nhớ.
- **Kiểm chứng:**
  - OpenMP ON: 3/3 CTest, 72/72 CLI, 55/55 Patterns.
  - OpenMP OFF: 2/2 CTest, 72/72 CLI, 55/55 Patterns.
- **Git:**
  - Branch: `feature/pattern-input`
  - Commit: `9aaed1b`
  - Message: `feat: load and deduplicate patterns by byte`
  - Commit time: 19/12/2026, 20:42:52.

#### 2.5. Khắc phục lỗi tích hợp

- **Thời gian:** 22/12/2026.
- **Nội dung yêu cầu:** Phân tích lỗi build phát sinh khi tiếp nhận mã nguồn từ các bước trước.
- **Các vấn đề phát hiện:**
  - CMake tham chiếu tới các tệp chưa được triển khai.
  - Bộ kiểm thử thuật toán sử dụng API chunk geometry cũ.
  - Cú pháp capture structured binding trong Aho–Corasick chưa phù hợp với C++17.
- **Xử lý:** Điều chỉnh cấu hình build, cập nhật API và sửa cú pháp không tương thích.
- **Kiểm chứng:** CTest đạt 10/10 với OpenMP ON và 9/9 với OpenMP OFF.
- **Git:**
  - Branch: `feature/sequential-search`
  - Commit: `1595e7e`
  - Message: `fix: restore staged build and C++17 compatibility`
  - Commit time: 22/12/2026, 20:53:57.

#### 2.6. Tìm kiếm tuần tự và đo thời gian (Bước 12)

- **Thời gian:** 22/12/2026.
- **Tóm tắt prompt:** Review mã nguồn theo `12.md`, kiểm tra `search_batch_seq`, `PhaseTimer`, các pha thực thi, xử lý ngoại lệ và định dạng timing.
- **Kết quả review:** Không phát hiện lỗi bắt buộc sửa trước khi commit. Ghi nhận đề xuất cải thiện việc kiểm soát định dạng stream và bổ sung kiểm thử.
- **Xử lý:** Giữ nguyên chức năng phù hợp với thiết kế; ghi nhận các đề xuất mở rộng cho giai đoạn tích hợp.
- **Kiểm chứng:**
  - OpenMP ON: 11/11 CTest, 26/26 test bổ sung.
  - OpenMP OFF: 10/10 CTest, 26/26 test bổ sung.
- **Git:**
  - Branch: `feature/sequential-search`
  - Commit: `eb976be`
  - Message: `feat: add sequential scanning and phase timers`
  - Commit time: 22/12/2026, 21:06:50.

#### 2.7. Ghi và bảo vệ kết quả đầu ra (Bước 13)

- **Thời gian:** 22/12/2026.
- **Tóm tắt prompt:** Review `OutputTransaction` và `MatchWriter` theo `13.md`; kiểm tra hard link, rollback, bảo vệ tệp cũ, thứ tự CSV, offset 64 bit và quản lý bộ nhớ.
- **Kết quả review:** Không phát hiện lỗi bắt buộc sửa. Ghi nhận các giới hạn liên quan đến hard link, đường dẫn Unicode và khóa tệp trên Windows.
- **Xử lý:** Giữ nguyên mã nguồn theo thiết kế; bàn giao các lưu ý về thứ tự khởi tạo đối tượng, đóng tệp và publish.
- **Kiểm chứng:**
  - OpenMP ON: 11/11 CTest, 24/24 test bổ sung.
  - OpenMP OFF: 10/10 CTest, 24/24 test bổ sung.
- **Git:**
  - Branch: `feature/sequential-search`
  - Commit: `7eb819b`
  - Message: `feat: stage match files and publish completed output`
  - Commit time: 22/12/2026, 22:18:01.

#### 2.8. Kiểm tra tích hợp ban đầu (Bước 18)

- **Thời gian:** 25/12/2026.
- **Nội dung yêu cầu:** Phân tích lỗi build và kiểm tra lịch sử Git của nhánh OpenMP.
- **Kết quả:** Xác định nhánh `feature/openmp-search` chưa kế thừa đầy đủ mã nguồn từ các bước trước.
- **Xử lý trong nhóm:** Báo cáo vấn đề cho trưởng nhóm. Sơn tiếp nhận bước 18, Vân chuyển sang thực hiện bước 19.

#### 2.9. Sinh dữ liệu và kiểm chứng độc lập (Bước 19)

- **Thời gian:** 25/12/2026.
- **Tóm tắt prompt:**
  - Review lần 1: Đối chiếu `make_data.py`, `benchlib.py` và `verify.py` với `19.md`; kiểm tra bộ đếm độc lập, mẫu trùng, khớp chồng lấn, CSV/JSON và các chỉ số hiệu năng.
  - Review lần 2: Kiểm tra bản sửa lỗi BOM, bộ kiểm thử và các trường hợp biên còn thiếu.
- **Kết quả review:** Xác nhận bản sửa BOM phù hợp với chương trình C++. Ghi nhận các trường hợp cần kiểm tra thêm khi tích hợp.
- **Xử lý:** Loại bỏ điều kiện bỏ qua tệp mẫu chỉ chứa BOM trong `read_words()`. Giữ nguyên ngưỡng kiểm tra timing sau khi đối chiếu `max_digits10` trong mã nguồn C++.
- **Kiểm chứng:**
  - Trước khi sửa: 18/19 test đạt.
  - Sau khi sửa: 19/19 test đạt.
  - Kiểm thử lại trong repository: 19/19 test đạt.
- **Git:**
  - Branch: `feature/benchmarks-and-docs`
  - Commit: `e45fb87`
  - Message: `feat: generate datasets and verify independent counts`
  - Commit time: 25/12/2026, 21:54:58.

### 3. Tổng hợp lịch sử Git

| Ngày | Commit | Nội dung |
|---|---|---|
| 17/12/2026 | `6c31bde` | Cấu hình CMake |
| 17/12/2026 | `9650d00` | Quản lý bộ nhớ và kiểm tra tràn số |
| 19/12/2026 | `f68abe7` | Xử lý CLI |
| 19/12/2026 | `9aaed1b` | Đọc và chuẩn hóa mẫu |
| 22/12/2026 | `1595e7e` | Sửa lỗi tích hợp |
| 22/12/2026 | `eb976be` | Tìm kiếm tuần tự và đo thời gian |
| 22/12/2026 | `7eb819b` | Ghi và bảo vệ kết quả |
| 25/12/2026 | `e45fb87` | Sinh dữ liệu và kiểm chứng độc lập |

Múi giờ của các commit: UTC+7.

### 4. Rà soát và tích hợp trong nhóm

- Bước 01–02 được tích hợp cùng bước 03–04 qua PR #2 (`3270349`).
- Bước 05–06 được sử dụng làm nền cho nhánh phát triển module IO.
- Bước 12–13 được bàn giao cho thành viên thực hiện bước 14–15, sau đó tích hợp qua PR #5 (`695cef6`).
- Bước 18 được chuyển giao cho trưởng nhóm sau khi phát hiện vấn đề tích hợp mã nguồn.
- Bước 19 được kiểm thử Python độc lập; phần kiểm thử tích hợp C++ được bàn giao cho trưởng nhóm.
- Bước 19 được tích hợp vào main qua PR #7 (`90db61a`).

### 5. Kiểm soát kết quả AI

- Đối chiếu các đề xuất với tài liệu thiết kế và mã nguồn.
- Kiểm tra các phát hiện trước khi áp dụng thay đổi.
- Trực tiếp thực hiện build, test, kiểm tra Git, commit và push.
- Không sử dụng kết quả review AI thay thế cho kết quả kiểm thử thực tế.

**Ghi chú:** Nội dung prompt được trình bày dưới dạng tóm tắt. Thời điểm commit được lấy từ lịch sử Git. Tài liệu ghi nhận các giai đoạn triển khai và review, không phải bản ghi đầy đủ mọi cuộc hội thoại AI.