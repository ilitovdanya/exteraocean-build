import Foundation
import SwiftSignalKit
import AccountContext
import TelegramCore
import SGLogging
import SGConfig
import SGWebAppExtensions

public enum SGAPITokenError {
    case generic(String? = nil)
}

public func getSGApiToken(context: AccountContext, botUsername: String = SG_CONFIG.botUsername) -> Signal<String, SGAPITokenError> {
    // MARK: OceanGram, Swiftgram's server does not know our accounts
    return .fail(.generic("Swiftgram API is not used"))
}

public func getSGSettingsURL(context: AccountContext, botUsername: String = SG_CONFIG.botUsername, url: String = SG_CONFIG.webappUrl, themeParams: [String: Any]? = nil) -> Signal<String, SGAPITokenError> {
    return Signal { subscriber in
        //      themeParams = generateWebAppThemeParams(
        //      context.sharedContext.currentPresentationData.with { $0 }.theme
        //      )
        var requestWebViewSignalDisposable: Disposable? = nil
        var requestUpdatePeerIsBlocked: Disposable? = nil
        let resolvePeerSignal = (
            context.engine.peers.resolvePeerByName(name: botUsername, referrer: nil)
            |> mapToSignal { result -> Signal<EnginePeer?, NoError> in
                guard case let .result(result) = result else {
                    return .complete()
                }
                return .single(result)
            }).start(next: { botPeer in
                if let botPeer = botPeer {
                    SGLogger.shared.log("SGAPI", "Botpeer found for \(botUsername)")
                    let requestWebViewSignal = context.engine.messages.requestWebView(peerId: botPeer.id, botId: botPeer.id, url: url, payload: nil, themeParams: themeParams, fromMenu: true, replyToMessageId: nil, threadId: nil)
                    
                    requestWebViewSignalDisposable = requestWebViewSignal.start(next: { webViewResult in
                        subscriber.putNext(webViewResult.url)
                        subscriber.putCompletion()
                    }, error: { e in
                        SGLogger.shared.log("SGAPI", "Webview request error, retrying with unblock")
                        // if e.errorDescription == "YOU_BLOCKED_USER" {
                        requestUpdatePeerIsBlocked = (context.engine.privacy.requestUpdatePeerIsBlocked(peerId: botPeer.id, isBlocked: false)
                          |> afterDisposed(
                            {
                                requestWebViewSignalDisposable?.dispose()
                                requestWebViewSignalDisposable = requestWebViewSignal.start(next: { webViewResult in
                                    SGLogger.shared.log("SGAPI", "Webview retry success \(webViewResult)")
                                    subscriber.putNext(webViewResult.url)
                                    subscriber.putCompletion()
                                }, error: { e in
                                    SGLogger.shared.log("SGAPI", "Webview retry failure \(e)")
                                    subscriber.putError(.generic("Webview retry failure \(e)"))
                                })
                            })).start()
                            // }
                    })
                    
                } else {
                    SGLogger.shared.log("SGAPI", "Botpeer not found for \(botUsername)")
                    subscriber.putError(.generic())
                }
            })
        
        return ActionDisposable {
            resolvePeerSignal.dispose()
            requestUpdatePeerIsBlocked?.dispose()
            requestWebViewSignalDisposable?.dispose()
        }
    }
}
