// 唯一的 Swift 适配程序。仅使用已安装的 Apple 语言包，不下载模型，不发起网络请求。
import Foundation
import NaturalLanguage
import Translation

@main
struct ToolTranslation {
    static func main() async {
        guard #available(macOS 26, *) else { exit(5) }
        let args = CommandLine.arguments
        guard args.count == 3,
              let text = String(data: FileHandle.standardInput.readDataToEndOfFile(), encoding: .utf8),
              !text.isEmpty else { exit(1) }
        let code = args[1] == "auto" ? NLLanguageRecognizer.dominantLanguage(for: text)?.rawValue : args[1]
        guard let code else { exit(1) }
        let source = Locale.Language(identifier: code)
        let target = Locale.Language(identifier: args[2])
        let status = await LanguageAvailability().status(from: source, to: target)
        guard status == .installed else { exit(status == .supported ? 2 : 3) }
        do {
            let session = TranslationSession(installedSource: source, target: target)
            let result = try await session.translate(text)
            FileHandle.standardOutput.write(Data(result.targetText.utf8))
        } catch { exit(4) }
    }
}
