#include "MidiToParamConverter.h"
#include "Arranger/Arranger.h"
#include "ParamWriter.h"
#include "PathText.h"

namespace Interpreter
{
    int MidiToParamConverter::Convert(const MidiSong& song, const std::filesystem::path& path,
                                      const MidiToParamOptions& options, MidiToParamReport* report)
    {
        if (report) *report = {};
        LastError = {};
        auto fail = [&](MidiErrorCode code, const std::string& message)
        {
            LastError.Code = code;
            LastError.Path = path;
            LastError.Message = message;
            return -1;
        };
        if (_wcsicmp(path.extension().c_str(), L".param") != 0)
            return fail(MidiErrorCode::InvalidArgument, "请另存为 .param 琴谱");

        ParamPlan plan;
        if (auto error = Arranger::Arrange(song, options, plan); !error.empty())
            return fail(MidiErrorCode::InvalidArgument, error);
        auto output = options;
        if (output.SongName.empty()) output.SongName = BackEnd::Utf8(path.stem());
        switch (WriteArrangedParam(path, output, plan))
        {
        case ParamWriteResult::Success:
            if (report) *report = plan.Report;
            return 0;
        case ParamWriteResult::InvalidKeys:
        case ParamWriteResult::ValidationFailed:
            return fail(MidiErrorCode::InvalidEventData, "生成的琴谱未通过播放校验，已取消保存");
        case ParamWriteResult::DirectoryFailed:
            return fail(MidiErrorCode::FileWriteFailed, "无法创建琴谱目录");
        default:
            return fail(MidiErrorCode::FileWriteFailed, "无法写入琴谱，请检查目录权限和文件占用");
        }
    }

    const MidiError& MidiToParamConverter::GetLastError() const
    {
        return LastError;
    }
}
