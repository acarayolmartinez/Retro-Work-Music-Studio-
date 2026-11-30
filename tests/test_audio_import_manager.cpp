#include "rms/audio/audio_import_manager.h"
#include "rms/audio/audio_project_manager.h"
#include "rms/audio/audio_import_config.h"
#include "rms/audio/audio_import_format.h"

#include <cassert>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void u16(std::vector<unsigned char>& out, std::uint16_t value) {
    out.push_back(static_cast<unsigned char>(value & 255));
    out.push_back(static_cast<unsigned char>((value >> 8) & 255));
}
void u32(std::vector<unsigned char>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<unsigned char>((value >> (8 * i)) & 255));
}
void id(std::vector<unsigned char>& out, const char* value) {
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<unsigned char>(value[i]));
}
void fixture(const std::string& path) {
    std::vector<unsigned char> body;
    id(body, "WAVE");
    id(body, "fmt "); u32(body, 16);
    u16(body, 1); u16(body, 1); u32(body, 44100);
    u32(body, 88200); u16(body, 2); u16(body, 16);
    id(body, "data"); u32(body, 4);
    u16(body, 0); u16(body, 16384);
    std::ofstream out(path.c_str(), std::ios::binary);
    out.write("RIFF", 4);
    const std::uint32_t size = static_cast<std::uint32_t>(body.size());
    out.put(static_cast<char>(size & 255));
    out.put(static_cast<char>((size >> 8) & 255));
    out.put(static_cast<char>((size >> 16) & 255));
    out.put(static_cast<char>((size >> 24) & 255));
    out.write(reinterpret_cast<const char*>(&body[0]),
              static_cast<std::streamsize>(body.size()));
}

} // namespace

int main() {
    const std::string wav_path = "rms_import_fixture.wav";
    fixture(wav_path);

    rms::audio::AudioProjectManager projects(1);
    rms::audio::AudioImportManager importer(projects);
    std::string error;

    assert(importer.import_wav(wav_path, &error));
    assert(error.empty());
    assert(projects.project().has_audio());
    assert(projects.project().audio()->sample_rate() == 44100);
    assert(projects.project().audio()->channel_count() == 1);
    assert(projects.project().audio()->frame_count() == 2);
    assert(projects.project().waveform().size() == 2);
    assert(projects.project().state() == rms::audio::AudioProjectState::AudioLoaded);
    assert(projects.is_modified());

    // Structured report includes file identity and decoded audio properties.
    const rms::audio::AudioImportReport success_report =
        importer.import_file_with_report(wav_path);
    assert(success_report.success);
    assert(success_report.file_path == wav_path);
    assert(success_report.file_name == wav_path);
    assert(success_report.file_extension == ".wav");
    assert(success_report.detected_format == "WAV");
    assert(success_report.error_message.empty());
    assert(success_report.sample_rate == 44100);
    assert(success_report.channel_count == 1);
    assert(success_report.duration_seconds > 0.0);

    const rms::audio::AudioImportReport unsupported_report =
        importer.import_file_with_report("folder/unknown.aiff");
    assert(!unsupported_report.success);
    assert(unsupported_report.file_name == "unknown.mp3");
    assert(unsupported_report.file_extension == ".mp3");
    assert(unsupported_report.detected_format == "Unknown");
    assert(!unsupported_report.error_message.empty());
    assert(unsupported_report.sample_rate == 0);

    // Explicit configuration controls waveform resolution.
    rms::audio::AudioImportConfig custom_config;
    custom_config.frames_per_waveform_point = 2;
    assert(importer.import_wav(wav_path, custom_config, &error));
    assert(projects.project().waveform().size() == 1);
    // Three earlier attempts plus this successful configured import.
    assert(importer.history().size() == 4);
    assert(importer.history().latest() != 0);
    assert(importer.history().latest()->success);
    assert(importer.successful_import_count() == 3);
    assert(importer.failed_import_count() == 1);
    assert(importer.recent_imports(2).size() == 2);
    assert(importer.recent_imports(1)[0].success);
    assert(importer.find_imports("FIXTURE.WAV").size() == 3);
    assert(importer.find_imports("not-present").empty());

    // Disabled WAV support and invalid settings are rejected transactionally.
    const std::size_t configured_frames = projects.project().audio()->frame_count();
    custom_config.allow_wav = false;
    assert(!importer.import_wav(wav_path, custom_config, &error));
    assert(!error.empty());
    assert(projects.project().audio()->frame_count() == configured_frames);

    custom_config.allow_wav = true;
    custom_config.frames_per_waveform_point = 0;
    assert(!importer.import_wav(wav_path, custom_config, &error));
    assert(!error.empty());
    assert(projects.project().audio()->frame_count() == configured_frames);

    // Unknown extensions remain disabled by default.
    const std::size_t old_frames = projects.project().audio()->frame_count();
    const std::size_t history_before_failure = importer.history().size();
    assert(!importer.import_file("song.aiff", &error));
    assert(importer.history().size() == history_before_failure + 1);
    assert(!importer.history().latest()->success);
    assert(error.find("extension") != std::string::npos);
    assert(projects.project().audio()->frame_count() == old_frames);
    assert(projects.is_modified());

    // A WAV file with a .wave extension is accepted by generic import.
    const std::string wave_path = "rms_import_fixture.wave";
    fixture(wave_path);

    // Per-extension policy rejects .wave when disabled.
    custom_config.frames_per_waveform_point = 2;
    custom_config.allow_wav = true;
    custom_config.allow_wave = false;
    assert(!importer.import_file(wave_path, custom_config, &error));
    assert(!error.empty());
    assert(projects.project().audio()->frame_count() == old_frames);
    custom_config.allow_wave = true;

    custom_config.allow_unknown_extensions = true;
    assert(!importer.import_file("song.aiff", custom_config, &error));
    assert(error.find("extension") != std::string::npos);
    assert(projects.project().audio()->frame_count() == old_frames);
    custom_config.allow_unknown_extensions = false;

    assert(importer.import_file(wave_path, &error));
    assert(error.empty());
    assert(projects.project().audio()->frame_count() == 2);

    // Missing supported files still fail without replacing the current project.
    assert(!importer.import_file("rms_missing_import.wav", &error));
    assert(!error.empty());
    assert(projects.project().audio()->frame_count() == old_frames);
    assert(projects.is_modified());
    std::remove(wave_path.c_str());

    // Automatic persistence stores every subsequent import attempt.
    const std::string history_path = "rms_import_manager_history.rmslog";
    assert(importer.configure_history_store(history_path, false, &error));
    assert(error.empty());
    assert(importer.save_history(&error));
    assert(error.empty());

    const std::size_t before_persisted_attempt = importer.history().size();
    assert(!importer.import_file("persisted-unsupported.aiff", &error));
    assert(importer.history().size() == before_persisted_attempt + 1);
    assert(importer.history_store_error().empty());

    rms::audio::AudioProjectManager restored_projects(1);
    rms::audio::AudioImportManager restored_importer(restored_projects);
    assert(restored_importer.configure_history_store(history_path, true, &error));
    assert(error.empty());
    assert(restored_importer.history().size() == importer.history().size());
    assert(restored_importer.history().latest() != 0);
    assert(restored_importer.history().latest()->file_name ==
           "persisted-unsupported.aiff");

    // A persistence error is exposed separately and does not undo an import.
    assert(importer.configure_history_store(".", false, &error));
    const rms::audio::AudioImportReport import_with_store_error =
        importer.import_file_with_report(wav_path);
    assert(import_with_store_error.success);
    assert(projects.project().has_audio());
    assert(!importer.history_store_error().empty());

    // Clearing persists the empty history when a working store is configured.
    assert(importer.configure_history_store(history_path, true, &error));
    assert(importer.clear_history(&error));
    assert(error.empty());
    assert(importer.history().empty());
    rms::audio::AudioProjectManager cleared_projects(1);
    rms::audio::AudioImportManager cleared_importer(cleared_projects);
    assert(cleared_importer.configure_history_store(history_path, true, &error));
    assert(cleared_importer.history().empty());

    // Failed persistence restores the in-memory entries.
    importer.import_file_with_report("clear-rollback.aiff");
    const std::size_t before_failed_clear = importer.history().size();
    assert(importer.configure_history_store(".", false, &error));
    assert(!importer.clear_history(&error));
    assert(importer.history().size() == before_failed_clear);
    assert(!error.empty());

    // Batch import processes every path and reports each result.
    const std::string batch_wav_one = "rms_batch_one.wav";
    const std::string batch_wav_two = "rms_batch_two.wav";
    fixture(batch_wav_one);
    fixture(batch_wav_two);
    const std::vector<std::string> empty_paths;
    const rms::audio::AudioImportBatchReport empty_batch =
        importer.import_files(empty_paths);
    assert(empty_batch.total_count() == 0);
    assert(empty_batch.successful_count == 0);
    assert(empty_batch.failed_count == 0);
    assert(empty_batch.all_succeeded());

    std::vector<std::string> successful_paths;
    successful_paths.push_back(batch_wav_one);
    successful_paths.push_back(batch_wav_two);
    const rms::audio::AudioImportBatchReport successful_batch =
        importer.import_files(successful_paths);
    assert(successful_batch.total_count() == 2);
    assert(successful_batch.successful_count == 2);
    assert(successful_batch.failed_count == 0);
    assert(successful_batch.all_succeeded());
    assert(successful_batch.reports[0].success);
    assert(successful_batch.reports[1].success);

    std::vector<std::string> mixed_paths;
    mixed_paths.push_back(batch_wav_one);
    std::remove("rms_batch_missing.wav");
    mixed_paths.push_back("rms_batch_missing.wav");
    mixed_paths.push_back("rms_batch_unknown.aiff");
    const rms::audio::AudioImportBatchReport mixed_batch =
        importer.import_files(mixed_paths);
    assert(mixed_batch.total_count() == 3);
    assert(mixed_batch.successful_count == 1);
    assert(mixed_batch.failed_count == 2);
    assert(!mixed_batch.all_succeeded());
    assert(mixed_batch.reports[0].success);
    assert(!mixed_batch.reports[1].success);
    assert(!mixed_batch.reports[2].success);
    assert(!mixed_batch.reports[1].error_message.empty());
    assert(!mixed_batch.reports[2].error_message.empty());

    // Retry only failed entries from the original batch. Repair the missing
    // WAV first; the unsupported MP3 remains a failed retry.
    fixture("rms_batch_missing.wav");
    const std::vector<std::size_t> no_exclusions;
    const std::size_t retry_history_before = importer.history().size();
    const rms::audio::AudioImportRetryReport retried_batch =
        importer.retry_failed_imports(mixed_batch, no_exclusions);
    assert(retried_batch.selection_valid);
    assert(retried_batch.failed_count == 2);
    assert(retried_batch.excluded_count == 0);
    assert(retried_batch.retried_count() == 2);
    assert(retried_batch.retries.successful_count == 1);
    assert(retried_batch.retries.failed_count == 1);
    assert(retried_batch.source_report_indices.size() == 2);
    assert(retried_batch.source_report_indices[0] == 1);
    assert(retried_batch.source_report_indices[1] == 2);
    assert(retried_batch.retries.reports[0].file_path ==
           mixed_batch.reports[1].file_path);
    assert(importer.history().size() == retry_history_before + 2);

    // Exclusions are expressed as indices in the original batch report.
    std::vector<std::size_t> exclude_mp3;
    exclude_mp3.push_back(2);
    const rms::audio::AudioImportRetryReport partial_retry =
        importer.retry_failed_imports(mixed_batch, exclude_mp3);
    assert(partial_retry.selection_valid);
    assert(partial_retry.failed_count == 1);
    assert(partial_retry.excluded_count == 1);
    assert(partial_retry.retried_count() == 1);
    assert(partial_retry.source_report_indices.size() == 1);
    assert(partial_retry.source_report_indices[0] == 1);
    assert(partial_retry.retries.reports[0].success);

    // A batch without failures produces a valid empty retry.
    const rms::audio::AudioImportRetryReport no_retry =
        importer.retry_failed_imports(successful_batch, no_exclusions);
    assert(no_retry.selection_valid);
    assert(no_retry.failed_count == 0);
    assert(no_retry.retried_count() == 0);
    assert(no_retry.source_report_indices.empty());

    // Empty exclusions and all-failed-entry exclusions are both supported.
    std::vector<std::size_t> exclude_both;
    exclude_both.push_back(1);
    exclude_both.push_back(2);
    const rms::audio::AudioImportRetryReport fully_excluded =
        importer.retry_failed_imports(mixed_batch, exclude_both);
    assert(fully_excluded.selection_valid);
    assert(fully_excluded.failed_count == 0);
    assert(fully_excluded.excluded_count == 2);
    assert(fully_excluded.retried_count() == 0);

    // Restore the missing-file fixture state for later batch fail-fast tests.
    std::remove("rms_batch_missing.wav");

    // Invalid exclusion lists fail atomically without importing.
    std::vector<std::size_t> duplicate_exclusions;
    duplicate_exclusions.push_back(1);
    duplicate_exclusions.push_back(1);
    const std::size_t invalid_retry_history = importer.history().size();
    const rms::audio::AudioImportRetryReport duplicate_retry =
        importer.retry_failed_imports(mixed_batch, duplicate_exclusions);
    assert(!duplicate_retry.selection_valid);
    assert(duplicate_retry.selection_error.find("unique") !=
           std::string::npos);
    assert(duplicate_retry.retried_count() == 0);
    assert(importer.history().size() == invalid_retry_history);

    std::vector<std::size_t> invalid_exclusion;
    invalid_exclusion.push_back(3);
    const rms::audio::AudioImportRetryReport invalid_retry =
        importer.retry_failed_imports(mixed_batch, invalid_exclusion);
    assert(!invalid_retry.selection_valid);
    assert(invalid_retry.selection_error.find("out of range") !=
           std::string::npos);
    assert(invalid_retry.retried_count() == 0);
    assert(importer.history().size() == invalid_retry_history);

    // Preflight validates paths/configuration without importing or recording history.
    std::vector<std::string> preflight_paths;
    preflight_paths.push_back(batch_wav_one);
    preflight_paths.push_back(batch_wav_one);
    preflight_paths.push_back("rms_preflight_missing.wav");
    preflight_paths.push_back("rms_preflight_unknown.aiff");
    preflight_paths.push_back("");
    const std::size_t preflight_history_before = importer.history().size();
    const rms::audio::AudioImportPreflightReport preflight =
        importer.validate_files(preflight_paths);
    assert(preflight.total_count() == 5);
    assert(preflight.valid_count == 1);
    assert(preflight.rejected_count == 4);
    assert(!preflight.all_valid());
    assert(preflight.entries[0].valid);
    assert(!preflight.entries[1].valid);
    assert(preflight.entries[1].duplicate);
    assert(preflight.entries[2].error_message.find("cannot be opened") !=
           std::string::npos);
    assert(preflight.entries[3].error_message.find("extension") !=
           std::string::npos);
    assert(preflight.entries[4].error_message.find("empty") !=
           std::string::npos);
    assert(importer.history().size() == preflight_history_before);

    rms::audio::AudioImportConfig invalid_preflight_config;
    invalid_preflight_config.frames_per_waveform_point = 0;
    const rms::audio::AudioImportPreflightReport invalid_preflight =
        importer.validate_files(successful_paths, invalid_preflight_config);
    assert(invalid_preflight.valid_count == 0);
    assert(invalid_preflight.rejected_count == 2);
    assert(!invalid_preflight.entries[0].error_message.empty());

    const rms::audio::AudioImportPreflightReport valid_preflight =
        importer.validate_files(successful_paths);
    assert(valid_preflight.all_valid());
    assert(valid_preflight.valid_count == 2);
    assert(valid_preflight.rejected_count == 0);

    // Selective import runs only preflight-approved entries and keeps the
    // original entry index for every attempted import.
    const std::size_t selective_history_before = importer.history().size();
    const rms::audio::AudioImportSelectiveBatchReport selective_batch =
        importer.import_validated_files(preflight_paths);
    assert(selective_batch.preflight.total_count() == 5);
    assert(selective_batch.preflight.valid_count == 1);
    assert(selective_batch.preflight.rejected_count == 4);
    assert(selective_batch.imported_count() == 1);
    assert(selective_batch.skipped_count() == 4);
    assert(selective_batch.imports.successful_count == 1);
    assert(selective_batch.imports.failed_count == 0);
    assert(selective_batch.imported_entry_indices.size() == 1);
    assert(selective_batch.imported_entry_indices[0] == 0);
    assert(selective_batch.imports.reports[0].file_path ==
           selective_batch.preflight.entries[0].file_path);
    assert(importer.history().size() == selective_history_before + 1);

    // Selective import also preserves mapping when the valid subset is limited.
    rms::audio::AudioImportBatchOptions selective_limit;
    selective_limit.max_files = 1;
    const rms::audio::AudioImportSelectiveBatchReport limited_selective =
        importer.import_validated_files(successful_paths,
                                        rms::audio::AudioImportConfig(),
                                        selective_limit);
    assert(limited_selective.preflight.valid_count == 2);
    assert(limited_selective.imported_count() == 1);
    assert(limited_selective.imports.pending_count == 1);
    assert(limited_selective.imports.limit_reached);
    assert(limited_selective.imported_entry_indices.size() == 1);
    assert(limited_selective.imported_entry_indices[0] == 0);

    const rms::audio::AudioImportSelectiveBatchReport rejected_selective =
        importer.import_validated_files(successful_paths,
                                        invalid_preflight_config);
    assert(rejected_selective.preflight.rejected_count == 2);
    assert(rejected_selective.imported_count() == 0);
    assert(rejected_selective.imports.pending_count == 0);
    assert(rejected_selective.imported_entry_indices.empty());

    // Explicit selection imports only the requested valid entries and keeps
    // their original indices even when the selection is not in file order.
    std::vector<std::size_t> chosen_indices;
    chosen_indices.push_back(1);
    const std::size_t selected_history_before = importer.history().size();
    const rms::audio::AudioImportSelectiveBatchReport chosen_batch =
        importer.import_selected_validated_files(successful_paths,
                                                  chosen_indices);
    assert(chosen_batch.selection_valid);
    assert(chosen_batch.selection_error.empty());
    assert(chosen_batch.selected_entry_indices.size() == 1);
    assert(chosen_batch.selected_entry_indices[0] == 1);
    assert(chosen_batch.imported_count() == 1);
    assert(chosen_batch.imports.successful_count == 1);
    assert(chosen_batch.imported_entry_indices.size() == 1);
    assert(chosen_batch.imported_entry_indices[0] == 1);
    assert(chosen_batch.imports.reports[0].file_path == batch_wav_two);
    assert(importer.history().size() == selected_history_before + 1);

    // Empty selection is valid and does not import anything.
    const std::vector<std::size_t> no_indices;
    const std::size_t empty_selection_history = importer.history().size();
    const rms::audio::AudioImportSelectiveBatchReport empty_selection =
        importer.import_selected_validated_files(successful_paths, no_indices);
    assert(empty_selection.selection_valid);
    assert(empty_selection.imported_count() == 0);
    assert(empty_selection.imports.pending_count == 0);
    assert(empty_selection.imported_entry_indices.empty());
    assert(importer.history().size() == empty_selection_history);

    // An index may refer to a rejected preflight entry; it is skipped safely.
    std::vector<std::size_t> rejected_index;
    rejected_index.push_back(1);
    const rms::audio::AudioImportSelectiveBatchReport rejected_choice =
        importer.import_selected_validated_files(preflight_paths,
                                                  rejected_index);
    assert(rejected_choice.selection_valid);
    assert(rejected_choice.imported_count() == 0);
    assert(rejected_choice.imported_entry_indices.empty());

    // Repeated or out-of-range indices invalidate the selection atomically.
    std::vector<std::size_t> repeated_indices;
    repeated_indices.push_back(0);
    repeated_indices.push_back(0);
    const std::size_t invalid_selection_history = importer.history().size();
    const rms::audio::AudioImportSelectiveBatchReport repeated_selection =
        importer.import_selected_validated_files(successful_paths,
                                                  repeated_indices);
    assert(!repeated_selection.selection_valid);
    assert(repeated_selection.selection_error.find("unique") !=
           std::string::npos);
    assert(repeated_selection.imported_count() == 0);
    assert(importer.history().size() == invalid_selection_history);

    std::vector<std::size_t> out_of_range_indices;
    out_of_range_indices.push_back(2);
    const rms::audio::AudioImportSelectiveBatchReport out_of_range_selection =
        importer.import_selected_validated_files(successful_paths,
                                                  out_of_range_indices);
    assert(!out_of_range_selection.selection_valid);
    assert(out_of_range_selection.selection_error.find("out of range") !=
           std::string::npos);
    assert(out_of_range_selection.imported_count() == 0);
    assert(importer.history().size() == invalid_selection_history);

    // Selection order is retained in the mapping and batch options still apply.
    std::vector<std::size_t> reverse_indices;
    reverse_indices.push_back(1);
    reverse_indices.push_back(0);
    rms::audio::AudioImportBatchOptions selected_limit;
    selected_limit.max_files = 1;
    const rms::audio::AudioImportSelectiveBatchReport selected_limited =
        importer.import_selected_validated_files(successful_paths,
                                                  reverse_indices,
                                                  rms::audio::AudioImportConfig(),
                                                  selected_limit);
    assert(selected_limited.selection_valid);
    assert(selected_limited.imported_count() == 1);
    assert(selected_limited.imports.pending_count == 1);
    assert(selected_limited.imports.limit_reached);
    assert(selected_limited.imported_entry_indices.size() == 1);
    assert(selected_limited.imported_entry_indices[0] == 1);
    assert(selected_limited.imports.reports[0].file_path == batch_wav_two);

    // Configurable batch limits, fail-fast, cancellation and progress.
    rms::audio::AudioImportBatchOptions limited_options;
    limited_options.max_files = 1;
    const rms::audio::AudioImportBatchReport limited_batch =
        importer.import_files(successful_paths, limited_options);
    assert(limited_batch.processed_count() == 1);
    assert(limited_batch.pending_count == 1);
    assert(limited_batch.limit_reached);
    assert(!limited_batch.cancelled);

    rms::audio::AudioImportBatchOptions fail_fast_options;
    fail_fast_options.stop_on_error = true;
    const rms::audio::AudioImportBatchReport fail_fast_batch =
        importer.import_files(mixed_paths, fail_fast_options);
    assert(fail_fast_batch.processed_count() == 2);
    assert(fail_fast_batch.successful_count == 1);
    assert(fail_fast_batch.failed_count == 1);
    assert(fail_fast_batch.pending_count == 1);
    assert(fail_fast_batch.stopped_on_error);

    bool cancel_batch = false;
    rms::audio::AudioImportBatchOptions cancel_options;
    cancel_options.cancel_requested = &cancel_batch;
    std::size_t progress_calls = 0;
    cancel_options.progress_callback =
        [&cancel_batch, &progress_calls](std::size_t processed,
                                         std::size_t pending) {
            ++progress_calls;
            assert(processed == 1);
            assert(pending == 1);
            cancel_batch = true;
        };
    const rms::audio::AudioImportBatchReport cancelled_batch =
        importer.import_files(successful_paths, cancel_options);
    assert(cancelled_batch.processed_count() == 1);
    assert(cancelled_batch.pending_count == 1);
    assert(cancelled_batch.cancelled);
    assert(progress_calls == 1);

    bool cancel_before_start = true;
    rms::audio::AudioImportBatchOptions pre_cancel_options;
    pre_cancel_options.cancel_requested = &cancel_before_start;
    const rms::audio::AudioImportBatchReport pre_cancelled_batch =
        importer.import_files(successful_paths, pre_cancel_options);
    assert(pre_cancelled_batch.processed_count() == 0);
    assert(pre_cancelled_batch.pending_count == 2);
    assert(pre_cancelled_batch.cancelled);

    std::remove(batch_wav_one.c_str());
    std::remove(batch_wav_two.c_str());
    std::remove("rms_batch_missing.wav");

    std::remove(history_path.c_str());
    std::remove(wav_path.c_str());
    std::cout << "AudioImportManager tests passed.\n";
    return 0;
}
