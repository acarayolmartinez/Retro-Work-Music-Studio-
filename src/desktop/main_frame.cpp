#include "rms/desktop/main_frame.h"

#include "rms/audio/audio_project.h"
#include "rms/audio/waveform_data.h"

#include <wx/button.h>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/filedlg.h>
#include <wx/font.h>
#include <wx/menu.h>
#include <wx/menuitem.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/statusbr.h>
#include <wx/slider.h>

#include <algorithm>
#include <cmath>
#include <exception>

#include <vector>

namespace rms {
namespace desktop {
namespace {

const int ID_MENU_OPEN_AUDIO = wxID_HIGHEST + 1;
const int ID_TIMER_PLAYBACK = wxID_HIGHEST + 2;
const int ID_BUTTON_ANALYZE = wxID_HIGHEST + 3;
const int ID_MENU_EXIT = wxID_EXIT;
const int ID_MENU_ABOUT = wxID_ABOUT;

wxStaticText* add_analysis_metric(wxWindow* parent, wxSizer* grid,
                                  const wxString& title,
                                  const wxString& initial_value) {
    wxBoxSizer* cell = new wxBoxSizer(wxVERTICAL);
    wxStaticText* caption = new wxStaticText(parent, wxID_ANY, title);
    wxFont caption_font = caption->GetFont();
    caption_font.SetWeight(wxFONTWEIGHT_BOLD);
    caption->SetFont(caption_font);
    wxStaticText* value = new wxStaticText(parent, wxID_ANY, initial_value);
    cell->Add(caption, 0, wxBOTTOM, 3);
    cell->Add(value, 0, wxEXPAND);
    grid->Add(cell, 1, wxEXPAND | wxALL, 6);
    return value;
}

} // namespace

class TimelineView : public wxPanel {
public:
    explicit TimelineView(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(-1, 220),
                  wxBORDER_SIMPLE),
          notes_(),
          sample_rate_(0),
          total_frames_(0),
          view_start_(0.0),
          view_span_(1.0),
          playhead_fraction_(-1.0) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, &TimelineView::on_paint, this);
        Bind(wxEVT_MOUSEWHEEL, &TimelineView::on_mouse_wheel, this);
    }

    void set_notes(const std::vector<audio::MelodyNote>& notes,
                   unsigned int sample_rate,
                   std::size_t total_frames) {
        notes_ = notes;
        sample_rate_ = sample_rate;
        total_frames_ = total_frames;
        view_start_ = 0.0;
        view_span_ = 1.0;
        playhead_fraction_ = -1.0;
        Refresh();
    }

    void set_playhead(double fraction) {
        if (fraction < 0.0)
            fraction = 0.0;
        if (fraction > 1.0)
            fraction = 1.0;
        playhead_fraction_ = fraction;
        Refresh(false);
    }

private:
    void on_mouse_wheel(wxMouseEvent& event) {
        if (notes_.empty() || total_frames_ == 0)
            return;

        const double old_span = view_span_;
        const double direction = event.GetWheelRotation() > 0 ? 1.0 : -1.0;
        if (event.ControlDown()) {
            const double factor = direction > 0 ? 0.8 : 1.25;
            const double new_span = std::max(
                0.02, std::min(1.0, old_span * factor));
            const double anchor = view_start_ + old_span * 0.5;
            const double anchor_ratio = 0.5;
            view_span_ = new_span;
            view_start_ = anchor - new_span * anchor_ratio;
        } else {
            view_start_ += direction * old_span * 0.15;
        }

        if (view_start_ < 0.0)
            view_start_ = 0.0;
        if (view_start_ + view_span_ > 1.0)
            view_start_ = 1.0 - view_span_;
        Refresh(false);
    }

    static wxString note_name(int midi_note) {
        static const char* names[] = {
            "C", "C#", "D", "D#", "E", "F",
            "F#", "G", "G#", "A", "A#", "B"
        };
        const int pitch_class = ((midi_note % 12) + 12) % 12;
        const int octave = midi_note / 12 - 1;
        return wxString::FromUTF8(names[pitch_class]) +
            wxString::Format("%d", octave);
    }

    void on_paint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        const wxSize size = GetClientSize();
        const int width = size.GetWidth();
        const int height = size.GetHeight();
        const int left = 58;
        const int right = 12;
        const int top = 28;
        const int bottom = 24;
        const int plot_width = width - left - right;
        const int plot_height = height - top - bottom;

        dc.SetBackground(wxBrush(wxColour(20, 25, 32)));
        dc.Clear();
        dc.SetTextForeground(wxColour(190, 200, 214));
        dc.DrawText("Melody timeline  |  Ctrl+wheel: zoom  |  Wheel: scroll",
                    12, 7);

        if (notes_.empty() || sample_rate_ == 0 || total_frames_ == 0 ||
            plot_width <= 0 || plot_height <= 0) {
            dc.DrawText("Run Analyze to display detected notes.",
                        left + 8, top + 12);
            return;
        }

        int minimum_note = 127;
        int maximum_note = 0;
        for (std::size_t i = 0; i < notes_.size(); ++i) {
            if (notes_[i].midi_note < 0 || notes_[i].midi_note > 127)
                continue;
            minimum_note = std::min(minimum_note, notes_[i].midi_note);
            maximum_note = std::max(maximum_note, notes_[i].midi_note);
        }
        if (minimum_note > maximum_note) {
            dc.DrawText("No pitched notes were detected.", left + 8, top + 12);
            return;
        }
        if (minimum_note == maximum_note) {
            minimum_note = std::max(0, minimum_note - 2);
            maximum_note = std::min(127, maximum_note + 2);
        } else {
            minimum_note = std::max(0, minimum_note - 1);
            maximum_note = std::min(127, maximum_note + 1);
        }

        const int note_range = maximum_note - minimum_note + 1;
        dc.SetFont(GetFont());
        for (int midi = minimum_note; midi <= maximum_note; ++midi) {
            const int y = top + (maximum_note - midi) * plot_height /
                note_range;
            const bool octave = (midi % 12) == 0;
            dc.SetPen(wxPen(octave ? wxColour(65, 77, 94)
                                   : wxColour(39, 47, 59), 1));
            dc.DrawLine(left, y, left + plot_width, y);
            if (octave || note_range <= 12)
                dc.DrawText(note_name(midi), 8, y - 7);
        }

        const double duration_seconds =
            static_cast<double>(total_frames_) /
            static_cast<double>(sample_rate_);
        const double visible_start = view_start_ * duration_seconds;
        const double visible_end =
            (view_start_ + view_span_) * duration_seconds;
        const double visible_duration = visible_end - visible_start;
        double tick_seconds = 1.0;
        if (visible_duration > 20.0)
            tick_seconds = 5.0;
        if (visible_duration > 50.0)
            tick_seconds = 10.0;
        if (visible_duration > 100.0)
            tick_seconds = 20.0;
        if (visible_duration < 5.0)
            tick_seconds = 0.5;
        if (visible_duration < 2.0)
            tick_seconds = 0.2;
        if (visible_duration < 0.8)
            tick_seconds = 0.1;

        const int first_tick = static_cast<int>(
            std::ceil(visible_start / tick_seconds));
        const int last_tick = static_cast<int>(
            visible_end / tick_seconds);
        for (int tick = first_tick; tick <= last_tick; ++tick) {
            const double time = tick * tick_seconds;
            const int x = left + static_cast<int>(
                (time - visible_start) / visible_duration * plot_width);
            dc.SetPen(wxPen(wxColour(43, 52, 65), 1));
            dc.DrawLine(x, top, x, top + plot_height);
            dc.DrawText(wxString::Format("%.1fs", time), x + 2,
                        top + plot_height + 3);
        }

        for (std::size_t i = 0; i < notes_.size(); ++i) {
            const audio::MelodyNote& note = notes_[i];
            if (note.midi_note < minimum_note ||
                note.midi_note > maximum_note ||
                note.duration_frames == 0)
                continue;
            const double start_fraction =
                static_cast<double>(note.start_frame) /
                static_cast<double>(total_frames_);
            const double end_fraction =
                static_cast<double>(note.start_frame + note.duration_frames) /
                static_cast<double>(total_frames_);
            if (end_fraction < view_start_ ||
                start_fraction > view_start_ + view_span_)
                continue;
            const double clipped_start =
                std::max(start_fraction, view_start_);
            const double clipped_end =
                std::min(end_fraction, view_start_ + view_span_);
            const int x1 = left + static_cast<int>(
                (clipped_start - view_start_) / view_span_ * plot_width);
            const int x2 = left + static_cast<int>(
                (clipped_end - view_start_) / view_span_ * plot_width);
            if (x2 <= x1)
                continue;
            const int row_height = std::max(3, plot_height / note_range);
            const int y = top + (maximum_note - note.midi_note) *
                plot_height / note_range;
            dc.SetPen(wxPen(wxColour(105, 224, 185), 1));
            dc.SetBrush(wxBrush(wxColour(55, 157, 132)));
            dc.DrawRoundedRectangle(x1, y + 1, x2 - x1,
                                    std::max(3, row_height - 2), 3);
        }

        if (playhead_fraction_ >= 0.0 &&
            playhead_fraction_ >= view_start_ &&
            playhead_fraction_ <= view_start_ + view_span_) {
            const double visible_fraction =
                (playhead_fraction_ - view_start_) / view_span_;
            const int playhead_x = left + static_cast<int>(
                visible_fraction * static_cast<double>(plot_width));
            dc.SetPen(wxPen(wxColour(255, 190, 75), 2));
            dc.DrawLine(playhead_x, top, playhead_x, top + plot_height);
        }
    }

    std::vector<audio::MelodyNote> notes_;
    unsigned int sample_rate_;
    std::size_t total_frames_;
    double view_start_;
    double view_span_;
    double playhead_fraction_;
};

class WaveformView : public wxPanel {
public:
    explicit WaveformView(wxWindow* parent)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                  wxBORDER_SIMPLE),
          points_(),
          playhead_fraction_(-1.0) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, &WaveformView::on_paint, this);
    }

    void set_waveform(const std::vector<audio::WaveformPoint>& points) {
        points_ = points;
        playhead_fraction_ = -1.0;
        Refresh();
    }

    void set_playhead(double fraction) {
        if (fraction < 0.0)
            fraction = 0.0;
        if (fraction > 1.0)
            fraction = 1.0;
        playhead_fraction_ = fraction;
        Refresh(false);
    }

private:
    void on_paint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        const wxSize size = GetClientSize();
        const int width = size.GetWidth();
        const int height = size.GetHeight();

        dc.SetBackground(wxBrush(wxColour(24, 28, 35)));
        dc.Clear();

        dc.SetPen(wxPen(wxColour(48, 55, 66), 1));
        for (int x = 0; x < width; x += 40)
            dc.DrawLine(x, 0, x, height);
        for (int y = 0; y < height; y += 28)
            dc.DrawLine(0, y, width, y);

        const int center = height / 2;
        dc.SetPen(wxPen(wxColour(75, 86, 101), 1));
        dc.DrawLine(0, center, width, center);

        if (points_.empty() || width <= 0 || height <= 0) {
            const wxString message = "Waveform view - no audio loaded";
            wxCoord text_width = 0;
            wxCoord text_height = 0;
            dc.SetTextForeground(wxColour(180, 190, 204));
            dc.GetTextExtent(message, &text_width, &text_height);
            dc.DrawText(message, (width - text_width) / 2,
                        (height - text_height) / 2);
            return;
        }

        dc.SetPen(wxPen(wxColour(75, 205, 170), 1));
        const int amplitude = height / 2 - 12;
        for (int x = 0; x < width; ++x) {
            const std::size_t index =
                static_cast<std::size_t>(x) * points_.size() /
                static_cast<std::size_t>(width);
            const audio::WaveformPoint& point =
                points_[index < points_.size() ? index : points_.size() - 1];
            const int top = center -
                static_cast<int>(point.maximum * amplitude);
            const int bottom = center -
                static_cast<int>(point.minimum * amplitude);
            dc.DrawLine(x, top, x, bottom);
        }

        if (playhead_fraction_ >= 0.0) {
            const int playhead_x = static_cast<int>(
                playhead_fraction_ * static_cast<double>(width - 1));
            dc.SetPen(wxPen(wxColour(255, 190, 75), 2));
            dc.DrawLine(playhead_x, 0, playhead_x, height);
        }
    }

    std::vector<audio::WaveformPoint> points_;
    double playhead_fraction_;
};

wxBEGIN_EVENT_TABLE(MainFrame, wxFrame)
    EVT_MENU(ID_MENU_OPEN_AUDIO, MainFrame::on_open_audio)
    EVT_MENU(ID_MENU_EXIT, MainFrame::on_exit)
    EVT_MENU(ID_MENU_ABOUT, MainFrame::on_about)
    EVT_TIMER(ID_TIMER_PLAYBACK, MainFrame::on_playback_timer)
wxEND_EVENT_TABLE()

MainFrame::MainFrame()
    : wxFrame(0, wxID_ANY, "RetroWorks Music Studio",
              wxDefaultPosition, wxSize(1100, 720)),
      project_manager_(1024),
      import_manager_(project_manager_),
      settings_manager_(),
      playback_controller_(settings_manager_),
      playback_timer_(this, ID_TIMER_PLAYBACK),
      waveform_view_(0),
      timeline_view_(0),
      project_status_(0),
      play_button_(0),
      stop_button_(0),
      pause_button_(0),
      position_slider_(0),
      analyze_button_(0),
      analysis_status_(0),
      tempo_value_(0),
      key_value_(0),
      duration_value_(0),
      meter_value_(0),
      melody_value_(0),
      transients_value_(0),
      peak_value_(0),
      rms_value_(0),
      confidence_value_(0),
      current_audio_name_() {
    wxMenu* file_menu = new wxMenu();
    file_menu->Append(ID_MENU_OPEN_AUDIO, "&Open Audio...\\tCtrl+O");
    file_menu->AppendSeparator();
    file_menu->Append(ID_MENU_EXIT, "E&xit\\tAlt-F4");

    wxMenu* help_menu = new wxMenu();
    help_menu->Append(ID_MENU_ABOUT, "&About RMS");

    wxMenuBar* menu_bar = new wxMenuBar();
    menu_bar->Append(file_menu, "&File");
    menu_bar->Append(help_menu, "&Help");
    SetMenuBar(menu_bar);

    wxPanel* root = new wxPanel(this, wxID_ANY);
    wxBoxSizer* root_sizer = new wxBoxSizer(wxVERTICAL);

    wxStaticText* heading = new wxStaticText(
        root, wxID_ANY, "Music Analyzer");
    wxFont heading_font = heading->GetFont();
    heading_font.SetPointSize(16);
    heading_font.SetWeight(wxFONTWEIGHT_BOLD);
    heading->SetFont(heading_font);
    root_sizer->Add(heading, 0, wxALL, 12);

    waveform_view_ = new WaveformView(root);
    root_sizer->Add(waveform_view_, 1, wxEXPAND | wxLEFT | wxRIGHT, 12);

    timeline_view_ = new TimelineView(root);
    root_sizer->Add(timeline_view_, 0, wxEXPAND | wxALL, 12);

    wxBoxSizer* transport_sizer = new wxBoxSizer(wxHORIZONTAL);
    play_button_ = new wxButton(root, wxID_ANY, "Play");
    pause_button_ = new wxButton(root, wxID_ANY, "Pause");
    stop_button_ = new wxButton(root, wxID_ANY, "Stop");
    play_button_->Enable(false);
    pause_button_->Enable(false);
    stop_button_->Enable(false);
    play_button_->Bind(wxEVT_BUTTON, &MainFrame::on_play, this);
    pause_button_->Bind(wxEVT_BUTTON, &MainFrame::on_pause, this);
    stop_button_->Bind(wxEVT_BUTTON, &MainFrame::on_stop, this);

    position_slider_ = new wxSlider(root, wxID_ANY, 0, 0, 1000,
                                    wxDefaultPosition, wxSize(220, -1),
                                    wxSL_HORIZONTAL);
    position_slider_->Enable(false);
    position_slider_->Bind(wxEVT_SLIDER, &MainFrame::on_seek, this);

    transport_sizer->Add(play_button_, 0, wxRIGHT, 8);
    transport_sizer->Add(pause_button_, 0, wxRIGHT, 8);
    transport_sizer->Add(stop_button_, 0, wxRIGHT, 8);
    transport_sizer->Add(position_slider_, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
    analyze_button_ = new wxButton(root, ID_BUTTON_ANALYZE, "Analyze");
    analyze_button_->Enable(false);
    analyze_button_->Bind(wxEVT_BUTTON, &MainFrame::on_analyze, this);
    transport_sizer->Add(analyze_button_, 0);
    transport_sizer->AddStretchSpacer(1);
    project_status_ = new wxStaticText(root, wxID_ANY, "No project loaded");
    transport_sizer->Add(project_status_, 0, wxALIGN_CENTER_VERTICAL);

    root_sizer->Add(transport_sizer, 0, wxEXPAND | wxALL, 12);

    wxStaticBoxSizer* analysis_box =
        new wxStaticBoxSizer(wxVERTICAL, root, "Musical analysis");
    wxGridSizer* metrics_grid = new wxGridSizer(3, 6, 12);
    tempo_value_ = add_analysis_metric(root, metrics_grid, "Tempo", "--");
    key_value_ = add_analysis_metric(root, metrics_grid, "Key", "--");
    duration_value_ = add_analysis_metric(root, metrics_grid, "Duration", "--");
    meter_value_ = add_analysis_metric(root, metrics_grid, "Time signature",
                                        "Not estimated");
    melody_value_ = add_analysis_metric(root, metrics_grid, "Melody notes", "--");
    transients_value_ = add_analysis_metric(root, metrics_grid, "Transients", "--");
    peak_value_ = add_analysis_metric(root, metrics_grid, "Peak", "--");
    rms_value_ = add_analysis_metric(root, metrics_grid, "RMS", "--");
    confidence_value_ = add_analysis_metric(root, metrics_grid, "Confidence",
                                             "--");
    analysis_box->Add(metrics_grid, 1, wxEXPAND | wxALL, 4);
    root_sizer->Add(analysis_box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    analysis_status_ = new wxStaticText(
        root, wxID_ANY, "Analysis: load audio and select Analyze.");
    root_sizer->Add(analysis_status_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
    root->SetSizer(root_sizer);

    CreateStatusBar(1);
    SetStatusText("Ready - open an audio file to begin");
    Centre();
}

void MainFrame::on_open_audio(wxCommandEvent&) {
    wxFileDialog dialog(
        this,
        "Open audio file",
        wxEmptyString,
        wxEmptyString,
#ifdef RMS_ENABLE_SNDFILE
        "Audio files (*.wav;*.wave;*.mp3;*.flac;*.ogg;*.oga)|*.wav;*.wave;*.mp3;*.flac;*.ogg;*.oga",
#else
        "WAV audio (*.wav;*.wave)|*.wav;*.wave",
#endif
        wxFD_OPEN | wxFD_FILE_MUST_EXIST);

    if (dialog.ShowModal() != wxID_OK)
        return;

    // Release the previous stream before AudioProject replaces its buffer.
    playback_timer_.Stop();
    playback_controller_.unload();

    const std::string path = dialog.GetPath().ToStdString();
    const audio::AudioImportReport report =
        import_manager_.import_file_with_report(path);

    if (!report.success) {
        refresh_transport_status();
        wxMessageBox(
            wxString::FromUTF8(report.error_message.c_str()),
            "Audio import failed",
            wxOK | wxICON_ERROR,
            this);
        SetStatusText("Audio import failed");
        return;
    }

    current_audio_name_ = report.file_name;
    refresh_project_view();
    SetStatusText(wxString("Loaded ") + dialog.GetFilename());
}

void MainFrame::on_play(wxCommandEvent&) {
    if (!playback_controller_.has_output()) {
        const std::string error = playback_controller_.output_error();
        SetStatusText(error.empty()
            ? "Audio output is not available"
            : wxString::FromUTF8(error.c_str()));
        return;
    }

    playback_controller_.play();
    if (playback_controller_.state() != audio::PlaybackState::Playing) {
        const std::string error = playback_controller_.output_error();
        SetStatusText(error.empty()
            ? "Unable to start audio playback"
            : wxString::FromUTF8(error.c_str()));
        return;
    }

    playback_timer_.Start(100);
    refresh_playhead();
    refresh_transport_status();
}

void MainFrame::on_pause(wxCommandEvent&) {
    if (!playback_controller_.has_output())
        return;

    if (playback_controller_.state() == audio::PlaybackState::Playing) {
        playback_controller_.pause();
        playback_timer_.Stop();
        SetStatusText("Playback paused");
    } else if (playback_controller_.state() == audio::PlaybackState::Paused) {
        playback_controller_.play();
        if (playback_controller_.state() == audio::PlaybackState::Playing) {
            playback_timer_.Start(100);
            SetStatusText("Playback resumed");
        } else {
            const std::string error = playback_controller_.output_error();
            SetStatusText(error.empty()
                ? "Unable to resume audio playback"
                : wxString::FromUTF8(error.c_str()));
        }
    }
    refresh_transport_status();
}

void MainFrame::on_seek(wxCommandEvent&) {
    const std::size_t duration = playback_controller_.duration_frames();
    if (duration == 0)
        return;

    const double fraction = static_cast<double>(position_slider_->GetValue()) /
        static_cast<double>(position_slider_->GetMax());
    const std::size_t frame = static_cast<std::size_t>(
        fraction * static_cast<double>(duration));
    playback_controller_.seek(frame);
    refresh_playhead();
    if (playback_controller_.state() != audio::PlaybackState::Playing &&
        playback_controller_.state() != audio::PlaybackState::Paused) {
        playback_timer_.Stop();
    }
    refresh_transport_status();
}

void MainFrame::on_analyze(wxCommandEvent&) {
    const audio::AudioBuffer* buffer = project_manager_.project().audio();
    if (buffer == 0) {
        SetStatusText("Load an audio file before analysis");
        return;
    }

    analyze_button_->Enable(false);
    analysis_status_->SetLabel("Analysis: processing audio...");
    SetStatusText("Analyzing audio...");
    wxYieldIfNeeded();

    try {
        project_manager_.project().analyze();
        const audio::AudioAnalysisResult& result =
            project_manager_.project().analysis();
        const wxString bpm = result.tempo.bpm > 0.0
            ? wxString::Format("%.1f BPM", result.tempo.bpm)
            : wxString("BPM unavailable");
        const wxString key = result.key.key.empty()
            ? wxString("Key unavailable")
            : wxString::FromUTF8(result.key.key.c_str());
        tempo_value_->SetLabel(bpm);
        key_value_->SetLabel(key);
        melody_value_->SetLabel(wxString::Format(
            "%lu", static_cast<unsigned long>(result.melody.size())));
        transients_value_->SetLabel(wxString::Format(
            "%lu", static_cast<unsigned long>(result.transients.size())));
        peak_value_->SetLabel(wxString::Format(
            "%.3f", static_cast<double>(result.metrics.peak_amplitude)));
        rms_value_->SetLabel(wxString::Format(
            "%.3f", static_cast<double>(result.metrics.rms_amplitude)));
        if (result.time_signature.valid()) {
            meter_value_->SetLabel(wxString::Format(
                "%d/%d", result.time_signature.numerator,
                result.time_signature.denominator));
        } else {
            meter_value_->SetLabel("Uncertain");
        }
        confidence_value_->SetLabel(wxString::Format(
            "Tempo %.0f%% / Key %.0f%% / Meter %.0f%%",
            result.tempo.confidence * 100.0,
            result.key.confidence * 100.0,
            result.time_signature.confidence * 100.0));
        analysis_status_->SetLabel(
            "Analysis complete. Meter is a heuristic estimate; verify by ear.");
        const audio::AudioBuffer* analyzed_buffer =
            project_manager_.project().audio();
        if (analyzed_buffer != 0) {
            timeline_view_->set_notes(
                result.melody, analyzed_buffer->sample_rate(),
                analyzed_buffer->frame_count());
        }
        Layout();
        SetStatusText("Audio analysis completed");
    } catch (const std::exception& error) {
        analysis_status_->SetLabel("Analysis failed.");
        SetStatusText(wxString::FromUTF8(error.what()));
    }

    analyze_button_->Enable(true);
}

void MainFrame::on_stop(wxCommandEvent&) {
    playback_timer_.Stop();
    playback_controller_.stop();
    refresh_playhead();
    refresh_transport_status();
    SetStatusText("Playback stopped");
}

void MainFrame::on_playback_timer(wxTimerEvent&) {
    if (playback_controller_.state() != audio::PlaybackState::Playing) {
        playback_timer_.Stop();
        refresh_playhead();
        refresh_transport_status();
        SetStatusText("Playback finished");
        return;
    }

    const double position = playback_controller_.position_seconds();
    refresh_playhead();
    const double duration =
        static_cast<double>(playback_controller_.duration_frames()) /
        static_cast<double>(project_manager_.project().audio()->sample_rate());
    SetStatusText(wxString::Format(
        "Playing  %.1f / %.1f s", position, duration));
}

void MainFrame::refresh_project_view() {
    const audio::AudioProject& project = project_manager_.project();
    waveform_view_->set_waveform(project.waveform());

    const audio::AudioBuffer* buffer = project.audio();
    if (buffer == 0) {
        playback_controller_.unload();
        project_status_->SetLabel("No project loaded");
        play_button_->Enable(false);
        pause_button_->Enable(false);
        stop_button_->Enable(false);
        position_slider_->Enable(false);
        position_slider_->SetValue(0);
        analyze_button_->Enable(false);
        timeline_view_->set_notes(std::vector<audio::MelodyNote>(), 0, 0);
        analysis_status_->SetLabel("Analysis: no audio loaded.");
        tempo_value_->SetLabel("--");
        key_value_->SetLabel("--");
        duration_value_->SetLabel("--");
        meter_value_->SetLabel("Not estimated");
        melody_value_->SetLabel("--");
        transients_value_->SetLabel("--");
        peak_value_->SetLabel("--");
        rms_value_->SetLabel("--");
        confidence_value_->SetLabel("--");
        return;
    }

    // The stream must use the imported file's native format. User settings
    // retain the selected device and buffer size, not a forced WAV format.
    audio::AudioSettings playback_settings = settings_manager_.settings();
    playback_settings.sample_rate = buffer->sample_rate();
    playback_settings.channel_count = buffer->channel_count();
    playback_controller_.load(*buffer, playback_settings, true);
    const bool output_ready = playback_controller_.has_output();
    play_button_->Enable(true);
    pause_button_->Enable(output_ready);
    stop_button_->Enable(output_ready);
    position_slider_->Enable(output_ready);
    position_slider_->SetValue(0);
    analyze_button_->Enable(true);
    timeline_view_->set_notes(std::vector<audio::MelodyNote>(), 0, 0);
    analysis_status_->SetLabel("Analysis: not run for this audio.");
    tempo_value_->SetLabel("--");
    key_value_->SetLabel("--");
    duration_value_->SetLabel(wxString::Format("%.2f s", 
        static_cast<double>(buffer->frame_count()) /
        static_cast<double>(buffer->sample_rate())));
    meter_value_->SetLabel("Not estimated");
    melody_value_->SetLabel("--");
    transients_value_->SetLabel("--");
    peak_value_->SetLabel("--");
    rms_value_->SetLabel("--");
    confidence_value_->SetLabel("--");

    const double duration =
        static_cast<double>(buffer->frame_count()) /
        static_cast<double>(buffer->sample_rate());
    const wxString details = wxString::Format(
        "%.2f s  |  %u Hz  |  %u ch",
        duration,
        static_cast<unsigned int>(buffer->sample_rate()),
        static_cast<unsigned int>(buffer->channel_count()));
    project_status_->SetLabel(
        wxString::FromUTF8(current_audio_name_.c_str()) + "  |  " + details);
    Layout();

    if (!output_ready) {
        const std::string error = playback_controller_.output_error();
        SetStatusText(error.empty()
            ? "Audio loaded - enable PortAudio to use playback"
            : wxString::FromUTF8(error.c_str()));
    }
}

void MainFrame::refresh_transport_status() {
    const bool has_audio = playback_controller_.has_audio();
    const bool has_output = playback_controller_.has_output();
    play_button_->Enable(has_audio);
    pause_button_->Enable(has_output);
    pause_button_->SetLabel(
        playback_controller_.state() == audio::PlaybackState::Paused
            ? "Resume" : "Pause");
    stop_button_->Enable(has_output);
    position_slider_->Enable(has_output && has_audio);
    analyze_button_->Enable(has_audio);
}

void MainFrame::refresh_playhead() {
    const std::size_t duration = playback_controller_.duration_frames();
    if (duration == 0) {
        waveform_view_->set_playhead(0.0);
        return;
    }

    const double fraction =
        static_cast<double>(playback_controller_.position_frame()) /
        static_cast<double>(duration);
    waveform_view_->set_playhead(fraction);
    timeline_view_->set_playhead(fraction);
    if (position_slider_ != 0) {
        const int slider_value = static_cast<int>(
            fraction * static_cast<double>(position_slider_->GetMax()));
        position_slider_->SetValue(std::max(0, std::min(
            position_slider_->GetMax(), slider_value)));
    }
}

void MainFrame::on_exit(wxCommandEvent&) {
    playback_timer_.Stop();
    playback_controller_.unload();
    Close(true);
}

void MainFrame::on_about(wxCommandEvent&) {
    wxMessageBox(
        "RetroWorks Music Studio\\n"
        "A C++11 music analysis and retro audio production studio.",
        "About RMS",
        wxOK | wxICON_INFORMATION,
        this);
}

} // namespace desktop
} // namespace rms
