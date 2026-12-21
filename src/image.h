static uint64_t CalculateHash(vector<uint8_t> &buffer) {
    return FNV1A64(buffer.data(), buffer.size());
}

struct Image {
    vector<uint8_t> data;
    char type;
    int trefc {0};
    int savedindex {-1};
    uint64_t hash {0};

    // This indicates a relative scale, where 1.0 means bitmap pixels match display pixels on
    // a low res 96 dpi display. On a high dpi screen it will look scaled up. Higher values
    // look better on most screens.
    // This is all relative to GetContentScalingFactor.
    double display_scale;
    int pixel_width {0};  // once shown, see System::Display()

    Image(uint64_t _hash, double _sc, vector<uint8_t> &&_data, char _type)
        : hash(_hash), display_scale(_sc), data(std::move(_data)), type(_type) {}

    bool ExportToDirectory(const wxString &directory) {
        wxString targetname = directory + wxString::Format("%llu", hash) + GetFileExtension();
        wxFFileOutputStream os(targetname, "w+b");
        return os.IsOk() && os.Write(data.data(), data.size()).IsOk();
    }

    wxString GetFileExtension() const {
        switch (type) {
            case 'J': return ".jpg";
            case 'I':
            default: return ".png";
        }
    }

    wxString MimeType() const { return type == 'J' ? "image/jpeg" : "image/png"; }
};
