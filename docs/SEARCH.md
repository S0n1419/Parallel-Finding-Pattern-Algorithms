# Luồng tìm kiếm

CLI đọc giới hạn trước khi cấp phát. PatternSet ánh xạ ID gốc sang UID để các mẫu trùng chỉ tìm một lần. Factory tạo chỉ mục KMP, Rabin-Karp hoặc Aho-Corasick.

BatchReader chia tệp thành khối có phần nhìn trước L−1 byte với L là độ dài mẫu dài nhất. Chỉ khối chứa byte đầu được nhận kết quả. Vòng tuần tự hoặc OpenMP ghi vào ChunkResult riêng. Phiên chỉ gộp lô thành công, sau đó mở rộng UID và ghi theo (offset, ID).

## Đo trên cùng tập dữ liệu

Tạo hai tệp data/raw/input.bin và data/raw/patterns.txt. Ghi lại CPU, RAM, phiên bản compiler, cờ tối ưu, kích thước tệp và số mẫu.

~~~powershell
python scripts/run_bench.py --binary build-search/psearch.exe --seq-binary build-search/psearch-seq.exe --input data/raw/input.bin --pattern-file data/raw/patterns.txt --algos kmp rabin-karp aho-corasick --threads 1 2 4 --schedules static dynamic guided --runs 7 --output build-search/bench-01
~~~

So số khớp với bộ đếm độc lập. Bỏ lượt làm nóng và lượt bị từ chối. Với cùng thuật toán, dữ liệu, kích thước khối và phạm vi đo, chia trung vị thời gian tuần tự cho trung vị thời gian song song để tính speedup. Chia speedup cho số luồng thực để tính hiệu suất.