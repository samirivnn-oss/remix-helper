// Remix Helper VST3: cầu nối giữa FL Studio và bộ phân tích Remix Helper (bridge.py).
// Giấy phép: AGPL-3.0 (theo JUCE bản mã nguồn mở).
#include <juce_audio_utils/juce_audio_utils.h>

namespace
{
juce::String vn (const char* text) { return juce::String::fromUTF8 (text); }
}

// Giữ tiến trình phân tích ở processor để đóng cửa sổ plugin không làm mất kết quả.
class Processor : public juce::AudioProcessor
{
public:
    Processor() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                                   .withOutput ("Out", juce::AudioChannelSet::stereo())) {}
    ~Processor() override { if (process.isRunning()) process.kill(); }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override   // cho tiếng đi thẳng qua
    {
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
                if (auto bpm = position->getBpm())
                    hostBpm = *bpm;
    }
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainInputChannelSet() == l.getMainOutputChannelSet();
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Remix Helper"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    // Nhớ thư mục kết quả theo project FL
    void getStateInformation (juce::MemoryBlock& data) override
    {
        const auto path = outDir.getFullPathName();
        data.replaceAll (path.toRawUTF8(), path.getNumBytesAsUTF8());
    }
    void setStateInformation (const void* data, int size) override
    {
        const auto path = juce::String::fromUTF8 (static_cast<const char*> (data), size);
        if (juce::File::isAbsolutePath (path))
            outDir = juce::File (path);
    }

    // Trả về chuỗi lỗi, rỗng nếu đã chạy.
    juce::String start (const juce::File& song, double bpm, int semi, int bass, bool split)
    {
        if (process.isRunning())
            return vn ("Đang phân tích bài trước, chờ chút.");
        const auto config = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                .getChildFile ("RemixHelper/engine.txt");
        juce::StringArray lines;
        config.readLines (lines);
        if (lines.size() < 2 || ! juce::File (lines[1]).getChildFile ("bridge.py").existsAsFile())
            return vn ("Chưa tìm thấy Remix Helper. Mở phần mềm (CHAY_WINDOWS) một lần rồi thử lại.");

        const juce::File app (lines[1]);
        outDir = app.getChildFile ("ket_qua")
                    .getChildFile ("vst_" + juce::String (juce::Time::currentTimeMillis()));
        outDir.createDirectory();

        juce::StringArray args { lines[0], "run", "--no-project", "--python", "3.10",
                                 "--with-requirements", app.getChildFile ("requirements.txt").getFullPathName(),
                                 app.getChildFile ("bridge.py").getFullPathName(), song.getFullPathName(),
                                 "--out", outDir.getFullPathName(), "--bpm", juce::String (bpm, 3),
                                 "--semi", juce::String (semi), "--bass", juce::String (bass),
                                 "--split", split ? "1" : "0" };
        if (! process.start (args, 0))
            return vn ("Không khởi động được bộ phân tích.");
        return {};
    }

    bool running() const { return process.isRunning(); }

    juce::File outDir;
    std::atomic<double> hostBpm { 0.0 };

private:
    mutable juce::ChildProcess process;
};

// Danh sách file kết quả: giữ chuột vào một dòng rồi kéo sang FL.
class FileList : public juce::ListBox, private juce::ListBoxModel
{
public:
    FileList() { setModel (this); setRowHeight (30); }
    juce::StringArray labels, paths;

private:
    int getNumRows() override { return labels.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        g.setColour (juce::Colour (selected ? 0xff3a4150 : 0xff262a32));
        g.fillRoundedRectangle (2.0f, 2.0f, (float) width - 4.0f, (float) height - 4.0f, 5.0f);
        g.setColour (juce::Colour (0xffe8eaed));
        g.setFont (15.0f);
        g.drawText (vn ("\xe2\xa0\xbf  ") + labels[row], 12, 0, width - 16, height, juce::Justification::centredLeft);
    }
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        return rows.isEmpty() ? juce::var() : juce::var (paths[rows[0]]);
    }
};

class Editor : public juce::AudioProcessorEditor,
               public juce::DragAndDropContainer,
               public juce::FileDragAndDropTarget,
               private juce::Timer
{
public:
    explicit Editor (Processor& p) : AudioProcessorEditor (p), owner (p)
    {
        choose.setButtonText (vn ("Chọn bài hát"));
        choose.onClick = [this] { pickSong(); };
        split.setButtonText (vn ("Tách vocal/trống/bass"));
        split.setToggleState (true, juce::dontSendNotification);
        follow.setButtonText (vn ("Khớp theo BPM của FL"));
        follow.setToggleState (true, juce::dontSendNotification);
        for (int s = -6; s <= 6; ++s)
            semi.addItem (vn ("Đổi tone ") + (s > 0 ? "+" : "") + juce::String (s), s + 7);
        semi.setSelectedId (7);
        bass.addItemList ({ "Bass offbeat", "Bass rolling", vn ("Bass nốt dài") }, 1);
        bass.setSelectedId (1);
        status.setText (vn ("Thả bài hát vào đây (mp3, wav, flac, ogg)."), juce::dontSendNotification);
        status.setJustificationType (juce::Justification::topLeft);
        for (auto* c : std::initializer_list<juce::Component*> { &choose, &split, &follow, &semi, &bass, &status, &files })
            addAndMakeVisible (c);
        setSize (460, 640);
        startTimerHz (2);
        timerCallback();
    }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff16181d)); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        auto row = area.removeFromTop (30);
        choose.setBounds (row.removeFromLeft (140));
        row.removeFromLeft (8);
        split.setBounds (row);
        row = area.removeFromTop (34).withTrimmedTop (6);
        follow.setBounds (row.removeFromLeft (190));
        semi.setBounds (row.removeFromLeft (120));
        row.removeFromLeft (6);
        bass.setBounds (row);
        status.setBounds (area.removeFromTop (96).withTrimmedTop (8));
        files.setBounds (area);
    }

    bool isInterestedInFileDrag (const juce::StringArray& dropped) override
    {
        for (auto& f : dropped)
            if (juce::File (f).hasFileExtension ("mp3;wav;flac;ogg"))
                return ! files.paths.contains (f);
        return false;
    }
    void filesDropped (const juce::StringArray& dropped, int, int) override
    {
        for (auto& f : dropped)
            if (juce::File (f).hasFileExtension ("mp3;wav;flac;ogg"))
            {
                analyse (juce::File (f));
                return;
            }
    }

    // Kéo ra ngoài cửa sổ plugin: chuyển thành kéo file thật của hệ điều hành
    bool shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails& details,
                                              juce::StringArray& out, bool& canMove) override
    {
        const auto path = details.description.toString();
        if (! juce::File::isAbsolutePath (path) || ! juce::File (path).existsAsFile())
            return false;
        out.add (path);
        canMove = false;
        return true;
    }

private:
    void pickSong()
    {
        chooser = std::make_unique<juce::FileChooser> (vn ("Chọn bài hát"), juce::File(), "*.mp3;*.wav;*.flac;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& c)
                              {
                                  if (c.getResult().existsAsFile())
                                      analyse (c.getResult());
                              });
    }

    void analyse (const juce::File& song)
    {
        const double bpm = follow.getToggleState() ? owner.hostBpm.load() : 0.0;
        const auto error = owner.start (song, bpm, semi.getSelectedId() - 7, bass.getSelectedId() - 1,
                                        split.getToggleState());
        if (error.isNotEmpty())
        {
            status.setText (error, juce::dontSendNotification);
            return;
        }
        shown = juce::File();
        files.labels.clear();
        files.paths.clear();
        files.updateContent();
        status.setText (vn ("Đang khởi động…"), juce::dontSendNotification);
    }

    void timerCallback() override
    {
        if (owner.outDir == juce::File() || owner.outDir == shown)
            return;
        const auto result = owner.outDir.getChildFile ("ket_qua.json");
        if (result.existsAsFile())
        {
            show (juce::JSON::parse (result.loadFileAsString()));
            shown = owner.outDir;
            return;
        }
        const auto step = owner.outDir.getChildFile ("status.txt");
        if (owner.running())
        {
            if (step.existsAsFile())
                status.setText (step.loadFileAsString() + vn ("…"), juce::dontSendNotification);
        }
        else if (owner.outDir.isDirectory())
        {
            status.setText (vn ("Bộ phân tích đã dừng mà chưa có kết quả. Xem log.txt trong:\n")
                                + owner.outDir.getFullPathName(), juce::dontSendNotification);
            shown = owner.outDir;
        }
    }

    void show (const juce::var& data)
    {
        files.labels.clear();
        files.paths.clear();
        if (data.hasProperty ("error"))
            status.setText (vn ("Lỗi: ") + data["error"].toString(), juce::dontSendNotification);
        else
        {
            status.setText (data["info"].toString() + "\n" + data["sections"].toString() + "\n"
                                + data["warn"].toString(), juce::dontSendNotification);
            if (auto* list = data["files"].getArray())
                for (auto& item : *list)
                {
                    files.labels.add (item["label"].toString());
                    files.paths.add (item["path"].toString());
                }
        }
        files.updateContent();
        files.repaint();
    }

    Processor& owner;
    juce::File shown;
    juce::TextButton choose;
    juce::ToggleButton split, follow;
    juce::ComboBox semi, bass;
    juce::Label status;
    FileList files;
    std::unique_ptr<juce::FileChooser> chooser;
};

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
