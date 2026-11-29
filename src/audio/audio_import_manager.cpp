#include "rms/audio/audio_import_manager.h"

#include "rms/audio/audio_file_reader.h"
#include "rms/audio/audio_import_format.h"
#include "rms/audio/audio_import_history_store.h"

#include <exception>
#include <fstream>
#include <memory>

namespace rms {
namespace audio {
namespace {

std::string file_name(const std::string& path) {
    const std::string::size_type slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string format_name(AudioImportFormat format) {
    switch (format) {
    case AudioImportFormat::Wav: return "WAV";
    case AudioImportFormat::Mp3: return "MP3";
    case AudioImportFormat::Flac: return "FLAC";
    case AudioImportFormat::Ogg: return "Ogg";
    default: return "Unknown";
    }
}

void set_error(std::string* error, const std::string& message) {
    if (error != 0) *error = message;
}

} // namespace

AudioImportManager::AudioImportManager(AudioProjectManager& project_manager)
    : project_manager_(project_manager),
      history_(),
      history_store_path_(),
      history_store_error_(),
      history_auto_save_(true) {
}

const AudioImportHistory& AudioImportManager::history() const {
    return history_;
}

std::size_t AudioImportManager::successful_import_count() const {
    return history_.successful_count();
}

std::size_t AudioImportManager::failed_import_count() const {
    return history_.failed_count();
}

std::vector<AudioImportReport> AudioImportManager::recent_imports(
    std::size_t limit) const {
    return history_.recent(limit);
}

std::vector<AudioImportReport> AudioImportManager::find_imports(
    const std::string& file_name_query) const {
    return history_.find_by_file_name(file_name_query);
}

bool AudioImportManager::clear_history(std::string* error) {
    AudioImportHistory previous = history_;
    history_.clear();
    if (!history_store_path_.empty() &&
        !AudioImportHistoryStore::save(history_, history_store_path_, error)) {
        history_ = previous;
        if (error != 0) history_store_error_ = *error;
        return false;
    }
    history_store_error_.clear();
    if (error != 0) error->clear();
    return true;
}

bool AudioImportManager::export_history_csv(
    const std::string& path, std::string* error) const {
    return AudioImportHistoryCsvExporter::save(history_, path, error);
}

bool AudioImportManager::export_imports_csv(
    const std::vector<AudioImportReport>& reports,
    const std::string& path, std::string* error) const {
    return AudioImportHistoryCsvExporter::save(reports, path, error);
}

bool AudioImportManager::export_filtered_history_csv(
    const std::string& path, AudioImportHistoryCsvFilter filter,
    AudioImportHistoryCsvOrder order, std::string* error) const {
    return AudioImportHistoryCsvExporter::save_filtered(
        history_.entries(), path, filter, order, error);
}

bool AudioImportManager::export_search_results_csv(
    const std::string& query, const std::string& path,
    AudioImportHistoryCsvOrder order, std::string* error) const {
    const std::vector<AudioImportReport> matches =
        history_.find_by_file_name(query);
    return AudioImportHistoryCsvExporter::save_filtered(
        matches, path, AudioImportHistoryCsvFilter::All, order, error);
}

bool AudioImportManager::configure_history_store(const std::string& path,
                                                  bool load_existing,
                                                  std::string* error) {
    if (path.empty()) {
        set_error(error, "History store path is empty.");
        return false;
    }

    if (load_existing) {
        AudioImportHistory loaded;
        std::string load_error;
        if (!AudioImportHistoryStore::load(path, loaded, &load_error)) {
            history_store_error_ = load_error;
            set_error(error, load_error);
            return false;
        }
        history_ = loaded;
    }

    history_store_path_ = path;
    history_store_error_.clear();
    if (error != 0) error->clear();
    return true;
}

bool AudioImportManager::save_history(std::string* error) {
    if (history_store_path_.empty()) {
        set_error(error, "History store has not been configured.");
        return false;
    }
    std::string store_error;
    if (!AudioImportHistoryStore::save(history_, history_store_path_,
                                       &store_error)) {
        history_store_error_ = store_error;
        set_error(error, store_error);
        return false;
    }
    history_store_error_.clear();
    if (error != 0) error->clear();
    return true;
}

bool AudioImportManager::load_history(std::string* error) {
    if (history_store_path_.empty()) {
        set_error(error, "History store has not been configured.");
        return false;
    }
    std::string store_error;
    if (!AudioImportHistoryStore::load(history_store_path_, history_,
                                       &store_error)) {
        history_store_error_ = store_error;
        set_error(error, store_error);
        return false;
    }
    history_store_error_.clear();
    if (error != 0) error->clear();
    return true;
}

const std::string& AudioImportManager::history_store_path() const {
    return history_store_path_;
}

const std::string& AudioImportManager::history_store_error() const {
    return history_store_error_;
}

void AudioImportManager::set_history_auto_save(bool enabled) {
    history_auto_save_ = enabled;
}

bool AudioImportManager::history_auto_save() const {
    return history_auto_save_;
}

void AudioImportManager::record_import(const AudioImportReport& report) {
    history_.add(report);
    if (history_auto_save_ && !history_store_path_.empty()) {
        // Persistence failures are reported separately and never change the
        // result of the audio import itself.
        save_history(&history_store_error_);
    }
}

bool AudioImportManager::import_wav(const std::string& path,
                                    std::string* error) {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return import_wav(path, config, error);
}

bool AudioImportManager::import_wav(const std::string& path,
                                    const AudioImportConfig& config,
                                    std::string* error) {
    return import_file(path, config, error);
}

AudioImportPreflightReport AudioImportManager::validate_files(
    const std::vector<std::string>& paths) const {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return validate_files(paths, config);
}

AudioImportPreflightReport AudioImportManager::validate_files(
    const std::vector<std::string>& paths,
    const AudioImportConfig& config) const {
    AudioImportPreflightReport result;
    result.entries.reserve(paths.size());

    for (std::vector<std::string>::const_iterator it = paths.begin();
         it != paths.end(); ++it) {
        AudioImportPreflightEntry entry;
        entry.file_path = *it;

        if (it->empty()) {
            entry.error_message = "File path is empty.";
        } else if (!config.is_valid()) {
            entry.error_message = config.validation_error();
        } else if (!config.allows_path(*it)) {
            entry.error_message =
                "The file extension is disabled or unsupported by the import configuration.";
        } else {
            for (std::vector<AudioImportPreflightEntry>::const_iterator prior =
                     result.entries.begin();
                 prior != result.entries.end(); ++prior) {
                if (prior->file_path == *it) {
                    entry.duplicate = true;
                    entry.error_message = "Duplicate file path in batch.";
                    break;
                }
            }

            if (entry.error_message.empty()) {
                std::ifstream input(it->c_str(), std::ios::binary);
                if (!input) {
                    entry.error_message = "File does not exist or cannot be opened.";
                }
            }
        }

        entry.valid = entry.error_message.empty();
        if (entry.valid) ++result.valid_count;
        else ++result.rejected_count;
        result.entries.push_back(entry);
    }
    return result;
}

AudioImportBatchReport AudioImportManager::import_files(
    const std::vector<std::string>& paths) {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return import_files(paths, config);
}

AudioImportBatchReport AudioImportManager::import_files(
    const std::vector<std::string>& paths,
    const AudioImportConfig& config) {
    return import_files(paths, config, AudioImportBatchOptions());
}

AudioImportBatchReport AudioImportManager::import_files(
    const std::vector<std::string>& paths,
    const AudioImportBatchOptions& options) {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return import_files(paths, config, options);
}

AudioImportBatchReport AudioImportManager::import_files(
    const std::vector<std::string>& paths,
    const AudioImportConfig& config,
    const AudioImportBatchOptions& options) {
    AudioImportBatchReport batch;
    const std::size_t allowed_count =
        options.max_files == 0 || options.max_files > paths.size()
            ? paths.size() : options.max_files;
    batch.reports.reserve(allowed_count);

    for (std::size_t index = 0; index < allowed_count; ++index) {
        if (options.cancel_requested != 0 && *options.cancel_requested) {
            batch.cancelled = true;
            break;
        }

        const AudioImportReport report =
            import_file_with_report(paths[index], config);
        batch.reports.push_back(report);
        if (report.success) ++batch.successful_count;
        else ++batch.failed_count;

        const std::size_t pending = paths.size() - batch.reports.size();
        if (options.progress_callback)
            options.progress_callback(batch.reports.size(), pending);

        if (!report.success && options.stop_on_error) {
            batch.stopped_on_error = true;
            break;
        }
        if (options.cancel_requested != 0 && *options.cancel_requested) {
            batch.cancelled = true;
            break;
        }
    }

    batch.pending_count = paths.size() - batch.reports.size();
    batch.limit_reached = options.max_files != 0 &&
        options.max_files < paths.size() &&
        batch.reports.size() == options.max_files &&
        !batch.cancelled && !batch.stopped_on_error;
    return batch;
}

AudioImportSelectiveBatchReport AudioImportManager::import_validated_files(
    const std::vector<std::string>& paths) {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return import_validated_files(paths, config, AudioImportBatchOptions());
}

AudioImportSelectiveBatchReport AudioImportManager::import_validated_files(
    const std::vector<std::string>& paths,
    const AudioImportConfig& config) {
    return import_validated_files(paths, config, AudioImportBatchOptions());
}

AudioImportSelectiveBatchReport AudioImportManager::import_validated_files(
    const std::vector<std::string>& paths,
    const AudioImportConfig& config,
    const AudioImportBatchOptions& options) {
    AudioImportSelectiveBatchReport result;
    result.preflight = validate_files(paths, config);

    std::vector<std::string> valid_paths;
    valid_paths.reserve(result.preflight.valid_count);
    result.imported_entry_indices.reserve(result.preflight.valid_count);

    for (std::size_t i = 0; i < result.preflight.entries.size(); ++i) {
        if (result.preflight.entries[i].valid) {
            valid_paths.push_back(result.preflight.entries[i].file_path);
            result.imported_entry_indices.push_back(i);
        }
    }

    result.imports = import_files(valid_paths, config, options);
    result.imported_entry_indices.resize(result.imports.processed_count());
    return result;
}

AudioImportSelectiveBatchReport AudioImportManager::import_selected_validated_files(
    const std::vector<std::string>& paths,
    const std::vector<std::size_t>& selected_indices) {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return import_selected_validated_files(
        paths, selected_indices, config, AudioImportBatchOptions());
}

AudioImportSelectiveBatchReport AudioImportManager::import_selected_validated_files(
    const std::vector<std::string>& paths,
    const std::vector<std::size_t>& selected_indices,
    const AudioImportConfig& config) {
    return import_selected_validated_files(
        paths, selected_indices, config, AudioImportBatchOptions());
}

AudioImportSelectiveBatchReport AudioImportManager::import_selected_validated_files(
    const std::vector<std::string>& paths,
    const std::vector<std::size_t>& selected_indices,
    const AudioImportConfig& config,
    const AudioImportBatchOptions& options) {
    AudioImportSelectiveBatchReport result;
    result.preflight = validate_files(paths, config);

    for (std::size_t i = 0; i < selected_indices.size(); ++i) {
        if (selected_indices[i] >= result.preflight.total_count()) {
            result.selection_valid = false;
            result.selection_error = "Selected preflight index is out of range.";
            return result;
        }
        for (std::size_t prior = 0; prior < i; ++prior) {
            if (selected_indices[prior] == selected_indices[i]) {
                result.selection_valid = false;
                result.selection_error = "Selected preflight indices must be unique.";
                return result;
            }
        }
    }

    result.selected_entry_indices = selected_indices;
    std::vector<std::string> selected_paths;
    selected_paths.reserve(selected_indices.size());
    result.imported_entry_indices.reserve(selected_indices.size());

    for (std::size_t i = 0; i < selected_indices.size(); ++i) {
        const std::size_t entry_index = selected_indices[i];
        if (result.preflight.entries[entry_index].valid) {
            selected_paths.push_back(result.preflight.entries[entry_index].file_path);
            result.imported_entry_indices.push_back(entry_index);
        }
    }

    result.imports = import_files(selected_paths, config, options);
    result.imported_entry_indices.resize(result.imports.processed_count());
    return result;
}

AudioImportRetryReport AudioImportManager::retry_failed_imports(
    const AudioImportBatchReport& original,
    const std::vector<std::size_t>& excluded_indices) {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return retry_failed_imports(
        original, excluded_indices, config, AudioImportBatchOptions());
}

AudioImportRetryReport AudioImportManager::retry_failed_imports(
    const AudioImportBatchReport& original,
    const std::vector<std::size_t>& excluded_indices,
    const AudioImportConfig& config) {
    return retry_failed_imports(
        original, excluded_indices, config, AudioImportBatchOptions());
}

AudioImportRetryReport AudioImportManager::retry_failed_imports(
    const AudioImportBatchReport& original,
    const std::vector<std::size_t>& excluded_indices,
    const AudioImportConfig& config,
    const AudioImportBatchOptions& options) {
    AudioImportRetryReport result;
    std::vector<bool> excluded(original.reports.size(), false);

    for (std::size_t i = 0; i < excluded_indices.size(); ++i) {
        const std::size_t index = excluded_indices[i];
        if (index >= original.reports.size()) {
            result.selection_valid = false;
            result.selection_error = "Excluded report index is out of range.";
            return result;
        }
        if (excluded[index]) {
            result.selection_valid = false;
            result.selection_error = "Excluded report indices must be unique.";
            return result;
        }
        excluded[index] = true;
    }

    std::vector<std::string> retry_paths;
    for (std::size_t i = 0; i < original.reports.size(); ++i) {
        if (!original.reports[i].success) {
            if (excluded[i]) {
                ++result.excluded_count;
            } else {
                retry_paths.push_back(original.reports[i].file_path);
                result.source_report_indices.push_back(i);
                ++result.failed_count;
            }
        }
    }

    result.retries = import_files(retry_paths, config, options);
    result.source_report_indices.resize(result.retries.processed_count());
    return result;
}

AudioImportReport AudioImportManager::import_file_with_report(
    const std::string& path) {
    AudioImportConfig config;
    config.frames_per_waveform_point =
        project_manager_.frames_per_waveform_point();
    return import_file_with_report(path, config);
}

AudioImportReport AudioImportManager::import_file_with_report(
    const std::string& path, const AudioImportConfig& config) {
    AudioImportReport report;
    report.file_path = path;
    report.file_name = file_name(path);
    report.file_extension = AudioImportFormatInfo::extension_from_path(path);

    const AudioImportFormat format = AudioImportFormatInfo::detect(path);
    report.detected_format = format_name(format);

    if (!config.is_valid()) {
        report.error_message = config.validation_error();
        record_import(report);
        return report;
    }
    if (!config.allows_path(path)) {
        report.error_message =
            "The file extension is disabled or unsupported by the import configuration.";
        record_import(report);
        return report;
    }

    try {
        std::unique_ptr<AudioBuffer> buffer;
        if (format != AudioImportFormat::Unknown) {
            buffer.reset(new AudioBuffer(AudioFileReader::read_audio(path)));
        } else {
            report.error_message = "The detected audio format is not supported.";
            record_import(report);
            return report;
        }

        report.sample_rate = buffer->sample_rate();
        report.channel_count = buffer->channel_count();
        report.duration_seconds =
            static_cast<double>(buffer->frame_count()) /
            static_cast<double>(buffer->sample_rate());

        project_manager_.project().load_audio(
            *buffer, config.frames_per_waveform_point);
        project_manager_.mark_modified();
        report.success = true;
        record_import(report);
        return report;
    } catch (const std::exception& exception) {
        report.error_message = exception.what();
        record_import(report);
        return report;
    }
}

bool AudioImportManager::import_file(const std::string& path,
                                     std::string* error) {
    const AudioImportReport report = import_file_with_report(path);
    if (error != 0) *error = report.error_message;
    return report.success;
}

bool AudioImportManager::import_file(const std::string& path,
                                     const AudioImportConfig& config,
                                     std::string* error) {
    const AudioImportReport report = import_file_with_report(path, config);
    if (error != 0) *error = report.error_message;
    return report.success;
}

} // namespace audio
} // namespace rms
