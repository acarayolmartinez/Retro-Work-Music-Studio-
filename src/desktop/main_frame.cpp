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

} // namespace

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
      project_status_(0),
      play_button_(0),
      stop_button_(0),
      analyze_button_(0),
      analysis_status_(0),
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

    wxBoxSizer* transport_sizer = new wxBoxSizer(wxHORIZONTAL);
    play_button_ = new wxButton(root, wxID_ANY, "Play");
    stop_button_ = new wxButton(root, wxID_ANY, "Stop");
    play_button_->Enable(false);
    stop_button_->Enable(false);
    play_button_->Bind(wxEVT_BUTTON, &MainFrame::on_play, this);
    stop_button_->Bind(wxEVT_BUTTON, &MainFrame::on_stop, this);

    transport_sizer->Add(play_button_, 0, wxRIGHT, 8);
    transport_sizer->Add(stop_button_, 0, wxRIGHT, 8);
    analyze_button_ = new wxButton(root, ID_BUTTON_ANALYZE, "Analyze");
    analyze_button_->Enable(false);
    analyze_button_->Bind(wxEVT_BUTTON, &MainFrame::on_analyze, this);
    transport_sizer->Add(analyze_button_, 0);
    transport_sizer->AddStretchSpacer(1);
    project_status_ = new wxStaticText(root, wxID_ANY, "No project loaded");
    transport_sizer->Add(project_status_, 0, wxALIGN_CENTER_VERTICAL);

    root_sizer->Add(transport_sizer, 0, wxEXPAND | wxALL, 12);

    analysis_status_ = new wxStaticText(
        root, wxID_ANY, "Analysis: load audio and select Analyze.");
    root_sizer->Add(analysis_status_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);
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
        const wxString summary =
            "Analysis: " + bpm + "  |  Key: " + key +
            wxString::Format(
                "  |  Melody notes: %lu  |  Transients: %lu\n"
                "Peak: %.3f  |  RMS: %.3f  |  Tempo confidence: %.2f  |  Key confidence: %.2f",
                static_cast<unsigned long>(result.melody.size()),
                static_cast<unsigned long>(result.transients.size()),
                static_cast<double>(result.metrics.peak_amplitude),
                static_cast<double>(result.metrics.rms_amplitude),
                result.tempo.confidence, result.key.confidence);
        analysis_status_->SetLabel(summary);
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
    waveform_view_->set_playhead(0.0);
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
        stop_button_->Enable(false);
        analyze_button_->Enable(false);
        analysis_status_->SetLabel("Analysis: no audio loaded.");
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
    stop_button_->Enable(output_ready);
    analyze_button_->Enable(true);
    analysis_status_->SetLabel("Analysis: not run for this audio.");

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
    play_button_->Enable(playback_controller_.has_audio());
    stop_button_->Enable(playback_controller_.has_output());
    analyze_button_->Enable(playback_controller_.has_audio());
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
