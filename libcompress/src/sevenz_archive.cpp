#include "compress/types.h"
#include "compress/archive_reader.h"
#include "compress/archive_writer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <archive.h>
#include <archive_entry.h>

#include "compress/detail/compat.h"

namespace fs = std::filesystem;

namespace compress {

namespace {

constexpr size_t BUFFER_SIZE = 65536;

// ======================================================================
//  7z Reader (uses libarchive)
// ======================================================================
class SevenZipReader : public ArchiveReader {
public:
    SevenZipReader(const std::string& path, const ArchiveOptions& opts)
        : path_(path), opts_(opts) {}

    ~SevenZipReader() override { close(); }

    Result<std::vector<ArchiveEntry>> entries() override {
        if (!open_handle())
            return Result<std::vector<ArchiveEntry>>{{}, Error::make(Error::IO_ERROR, "Cannot open 7z")};
        close();
        open_handle();

        std::vector<ArchiveEntry> result;
        struct archive_entry* ae = nullptr;
        while (archive_read_next_header(handle_, &ae) == ARCHIVE_OK) {
            ArchiveEntry e;
            e.path = archive_entry_pathname_utf8(ae)
                ? archive_entry_pathname_utf8(ae) : archive_entry_pathname(ae);
            e.size = static_cast<uint64_t>(archive_entry_size(ae));
            e.is_directory = archive_entry_filetype(ae) == AE_IFDIR;
            e.is_symlink = archive_entry_filetype(ae) == AE_IFLNK;
            e.is_encrypted = archive_entry_is_encrypted(ae) != 0;
            if (archive_entry_mtime_is_set(ae))
                e.last_modified = std::chrono::system_clock::from_time_t(archive_entry_mtime(ae));
            result.push_back(e);
            archive_read_data_skip(handle_);
        }
        return Result<std::vector<ArchiveEntry>>{result, Error::ok()};
    }

    Error extract(const std::string& output_dir) override {
        std::string out = output_dir.empty() ? opts_.output_dir : output_dir;
        if (out.empty()) out = fs::current_path().string();
        close();
        if (!open_handle())
            return Error::make(Error::IO_ERROR, "Cannot open 7z");

        struct archive_entry* ae = nullptr;
        while (archive_read_next_header(handle_, &ae) == ARCHIVE_OK) {
            const char* name = archive_entry_pathname_utf8(ae)
                ? archive_entry_pathname_utf8(ae) : archive_entry_pathname(ae);
            if (!name || !*name) continue;
            std::string safe = safe_entry_name(name);
            if (safe.empty()) continue;
            fs::path fpath;
            if (!safe_extract_path(out, safe, fpath)) continue;

            if (archive_entry_filetype(ae) == AE_IFDIR) {
                fs::create_directories(fpath);
                archive_read_data_skip(handle_);
                continue;
            }
            fs::create_directories(fpath.parent_path());
            if (archive_entry_filetype(ae) == AE_IFLNK) {
                const char* target = archive_entry_symlink(ae);
                if (target) {
                    fs::path tgt(target);
                    if (safe_symlink_target(out, fpath, tgt)) {
                        std::error_code ec;
                        fs::remove(fpath, ec);
                        fs::create_symlink(tgt.string(), fpath, ec);
                    }
                }
                archive_read_data_skip(handle_);
                continue;
            }
            if (opts_.overwrite == OverwriteMode::SKIP && fs::exists(fpath)) continue;

            FILE* fp = nullptr;
            if (fopen_s(&fp, fpath.string().c_str(), "wb") != 0 || !fp) {
                archive_read_data_skip(handle_);
                continue;
            }
            char buf[BUFFER_SIZE];
            while (true) {
                auto nread = archive_read_data(handle_, buf, sizeof(buf));
                if (nread <= 0) break;
                fwrite(buf, 1, static_cast<size_t>(nread), fp);
            }
            fclose(fp);
            if (archive_entry_mtime_is_set(ae)) {
                time_t mtime = archive_entry_mtime(ae);
                using namespace std::chrono;
                auto sctp = system_clock::from_time_t(mtime);
                fs::last_write_time(fpath,
                    fs::file_time_type(
                        duration_cast<fs::file_time_type::duration>(sctp.time_since_epoch())
                    )
                );
            }
        }
        return Error::ok();
    }

    Error extract_entry(const std::string& archive_path, const std::string& output_path) override {
        std::string target = archive_path;
        std::replace(target.begin(), target.end(), '\\', '/');
        close();
        if (!open_handle())
            return Error::make(Error::IO_ERROR, "Cannot open 7z");

        struct archive_entry* ae = nullptr;
        while (archive_read_next_header(handle_, &ae) == ARCHIVE_OK) {
            const char* name = archive_entry_pathname_utf8(ae)
                ? archive_entry_pathname_utf8(ae) : archive_entry_pathname(ae);
            if (!name) continue;
            if (target == name) {
                std::string out = output_path.empty() ? target : output_path;
                fs::path fpath(out);
                fs::create_directories(fpath.parent_path());
                FILE* fp = nullptr;
                if (fopen_s(&fp, fpath.string().c_str(), "wb") != 0 || !fp)
                    return Error::make(Error::PERMISSION_DENIED);
                char buf[BUFFER_SIZE];
                while (true) {
                    auto nread = archive_read_data(handle_, buf, sizeof(buf));
                    if (nread <= 0) break;
                    fwrite(buf, 1, static_cast<size_t>(nread), fp);
                }
                fclose(fp);
                return Error::ok();
            }
            archive_read_data_skip(handle_);
        }
        return Error::make(Error::FILE_NOT_FOUND, "Entry not found");
    }

    Result<std::vector<char>> read_entry(const std::string& archive_path) override {
        std::string target = archive_path;
        std::replace(target.begin(), target.end(), '\\', '/');
        close();
        if (!open_handle())
            return Result<std::vector<char>>{{}, Error::make(Error::IO_ERROR, "Cannot open 7z")};

        struct archive_entry* ae = nullptr;
        while (archive_read_next_header(handle_, &ae) == ARCHIVE_OK) {
            const char* name = archive_entry_pathname_utf8(ae)
                ? archive_entry_pathname_utf8(ae) : archive_entry_pathname(ae);
            if (!name) continue;
            if (target == name) {
                std::vector<char> data;
                char buf[BUFFER_SIZE];
                while (true) {
                    auto nread = archive_read_data(handle_, buf, sizeof(buf));
                    if (nread <= 0) break;
                    data.insert(data.end(), buf, buf + nread);
                }
                return Result<std::vector<char>>{data, Error::ok()};
            }
            archive_read_data_skip(handle_);
        }
        return Result<std::vector<char>>{{}, Error::make(Error::FILE_NOT_FOUND)};
    }

    Error close() override {
        if (handle_) {
            archive_read_close(handle_);
            archive_read_free(handle_);
            handle_ = nullptr;
        }
        opened_ = false;
        return Error::ok();
    }

    ArchiveInfo info() const override { return info_; }
    bool is_open() const override { return opened_; }

private:
    bool open_handle() {
        if (opened_) return true;
        handle_ = archive_read_new();
        if (!handle_) return false;
        archive_read_support_filter_all(handle_);
        archive_read_support_format_7zip(handle_);
        if (!opts_.password.empty())
            archive_read_add_passphrase(handle_, opts_.password.c_str());
        int r = archive_read_open_filename(handle_, path_.c_str(), BUFFER_SIZE);
        if (r != ARCHIVE_OK) {
            archive_read_free(handle_);
            handle_ = nullptr;
            return false;
        }
        opened_ = true;
        info_.path = path_;
        info_.format = Format::SEVEN_ZIP;
        info_.is_encrypted = !opts_.password.empty();
        return true;
    }

    std::string path_;
    ArchiveOptions opts_;
    ArchiveInfo info_;
    struct archive* handle_ = nullptr;
    bool opened_ = false;
};

// ======================================================================
//  7z Writer (uses libarchive)
// ======================================================================
class SevenZipWriter : public ArchiveWriter {
public:
    SevenZipWriter(const std::string& path, const ArchiveOptions& opts)
        : path_(path), opts_(opts) {}

    ~SevenZipWriter() override { close(); }

    Error add_file(const std::string& disk_path, const std::string& archive_path) override {
        if (!open_handle())
            return Error::make(Error::IO_ERROR, "Cannot open 7z for writing");

        fs::path src(disk_path);
        if (!fs::exists(src)) return Error::make(Error::FILE_NOT_FOUND, disk_path);
        if (fs::is_directory(src)) return add_directory(disk_path);

        std::string name = archive_path.empty() ? src.filename().string() : archive_path;
        std::replace(name.begin(), name.end(), '\\', '/');

        struct archive_entry* entry = archive_entry_new();
        archive_entry_set_pathname_utf8(entry, name.c_str());
        archive_entry_set_size(entry, static_cast<int64_t>(fs::file_size(src)));
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);

        auto ft = fs::last_write_time(src);
        using namespace std::chrono;
        auto sys_tp = system_clock::time_point(
            duration_cast<system_clock::duration>(ft.time_since_epoch())
        );
        archive_entry_set_mtime(entry, system_clock::to_time_t(sys_tp), 0);

        int r = archive_write_header(handle_, entry);
        archive_entry_free(entry);
        if (r != ARCHIVE_OK)
            return Error::make(Error::IO_ERROR, archive_error_string(handle_));

        FILE* fp = nullptr;
        if (fopen_s(&fp, disk_path.c_str(), "rb") != 0 || !fp)
            return Error::make(Error::FILE_NOT_FOUND, disk_path);

        char buf[BUFFER_SIZE];
        size_t nread = 0;
        while ((nread = fread(buf, 1, sizeof(buf), fp)) > 0) {
            if (archive_write_data(handle_, buf, nread) < 0) {
                fclose(fp);
                return Error::make(Error::IO_ERROR, archive_error_string(handle_));
            }
        }
        fclose(fp);
        ++total_entries_;
        return Error::ok();
    }

    Error add_directory(const std::string& disk_path) override {
        if (!open_handle())
            return Error::make(Error::IO_ERROR, "Cannot open 7z for writing");

        fs::path dir = clean_dir_path(disk_path);
        if (!fs::is_directory(dir)) return add_file(disk_path, "");

        std::string name = dir.filename().string() + "/";
        std::replace(name.begin(), name.end(), '\\', '/');

        struct archive_entry* entry = archive_entry_new();
        archive_entry_set_pathname_utf8(entry, name.c_str());
        archive_entry_set_size(entry, 0);
        archive_entry_set_filetype(entry, AE_IFDIR);
        archive_entry_set_perm(entry, 0755);
        archive_write_header(handle_, entry);
        archive_entry_free(entry);
        ++total_entries_;

        fs::path base_parent = dir.has_parent_path() ? dir.parent_path() : fs::path(".");
        for (auto& fe : fs::recursive_directory_iterator(dir)) {
            std::string ap = fs::relative(fe.path(), base_parent).string();
            std::replace(ap.begin(), ap.end(), '\\', '/');
            if (fe.is_directory()) {
                std::string d = ap + "/";
                struct archive_entry* de = archive_entry_new();
                archive_entry_set_pathname_utf8(de, d.c_str());
                archive_entry_set_size(de, 0);
                archive_entry_set_filetype(de, AE_IFDIR);
                archive_entry_set_perm(de, 0755);
                archive_write_header(handle_, de);
                archive_entry_free(de);
                ++total_entries_;
            } else {
                Error err = add_file(fe.path().string(), ap);
                if (err) return err;
            }
        }
        return Error::ok();
    }

    Error add_from_memory(const std::string& archive_path, const void* data, size_t size) override {
        if (!open_handle())
            return Error::make(Error::IO_ERROR, "Cannot open 7z for writing");

        std::string name = archive_path;
        std::replace(name.begin(), name.end(), '\\', '/');

        struct archive_entry* entry = archive_entry_new();
        archive_entry_set_pathname_utf8(entry, name.c_str());
        archive_entry_set_size(entry, static_cast<int64_t>(size));
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);

        int r = archive_write_header(handle_, entry);
        archive_entry_free(entry);
        if (r != ARCHIVE_OK)
            return Error::make(Error::IO_ERROR, archive_error_string(handle_));

        if (size > 0 && archive_write_data(handle_, data, size) < 0) {
            return Error::make(Error::IO_ERROR, archive_error_string(handle_));
        }
        ++total_entries_;
        return Error::ok();
    }

    Error close() override {
        int r = ARCHIVE_OK;
        if (handle_) {
            r = archive_write_close(handle_);
            archive_write_free(handle_);
            handle_ = nullptr;
        }
        opened_ = false;
        if (r != ARCHIVE_OK) {
            return Error::make(Error::IO_ERROR, "Failed to finalize 7z archive");
        }
        return Error::ok();
    }

    ArchiveInfo info() const override {
        ArchiveInfo info;
        info.path = path_;
        info.format = Format::SEVEN_ZIP;
        info.total_entries = total_entries_;
        info.is_encrypted = !opts_.password.empty();
        return info;
    }

    bool is_open() const override { return opened_; }

private:
    bool open_handle() {
        if (opened_) return true;
        handle_ = archive_write_new();
        if (!handle_) return false;

        archive_write_set_format_7zip(handle_);
        if (opts_.compression_level >= 0) {
            std::string lvl = std::to_string(std::clamp(opts_.compression_level, 0, 9));
            archive_write_set_format_option(handle_, "7zip", "compression-level", lvl.c_str());
        }

        int r = archive_write_open_filename(handle_, path_.c_str());
        if (r != ARCHIVE_OK) {
            archive_write_free(handle_);
            handle_ = nullptr;
            return false;
        }
        opened_ = true;
        return true;
    }

    std::string path_;
    ArchiveOptions opts_;
    struct archive* handle_ = nullptr;
    uint64_t total_entries_ = 0;
    bool opened_ = false;
};

} // anonymous namespace

std::unique_ptr<ArchiveReader> create_sevenz_reader(const std::string& path,
                                                     const ArchiveOptions& opts) {
    return std::make_unique<SevenZipReader>(path, opts);
}

std::unique_ptr<ArchiveWriter> create_sevenz_writer(const std::string& path,
                                                     const ArchiveOptions& opts) {
    return std::make_unique<SevenZipWriter>(path, opts);
}

} // namespace compress
