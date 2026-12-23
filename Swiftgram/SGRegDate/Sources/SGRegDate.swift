import Foundation
import SwiftSignalKit
import TelegramPresentationData

import SGLogging
import SGStrings
import SGRegDateScheme
import AccountContext
import SGSimpleSettings
import SGAPI
import SGAPIToken
import SGDeviceToken

public enum RegDateError {
    case generic
}

public func getRegDate(context: AccountContext, peerId: Int64) -> Signal<RegDate?, NoError> {
    return .single(nil)
}
