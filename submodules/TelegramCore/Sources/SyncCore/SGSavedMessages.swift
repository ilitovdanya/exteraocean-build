import Foundation
import Postbox
import SGSimpleSettings

// MARK: OceanGram

/// Marks a message that was deleted on the server but is kept on this device.
public final class SGDeletedMessageAttribute: MessageAttribute {
    public let date: Int32
    
    public init(date: Int32) {
        self.date = date
    }
    
    required public init(decoder: PostboxDecoder) {
        self.date = decoder.decodeInt32ForKey("d", orElse: 0)
    }
    
    public func encode(_ encoder: PostboxEncoder) {
        encoder.encodeInt32(self.date, forKey: "d")
    }
}

/// Previous texts of an edited message, oldest first.
public final class SGEditHistoryMessageAttribute: MessageAttribute {
    private static let maxEntries: Int = 50
    
    public let texts: [String]
    public let dates: [Int32]
    
    public init(texts: [String], dates: [Int32]) {
        self.texts = texts
        self.dates = dates
    }
    
    required public init(decoder: PostboxDecoder) {
        self.texts = decoder.decodeStringArrayForKey("t")
        self.dates = decoder.decodeInt32ArrayForKey("d")
    }
    
    public func encode(_ encoder: PostboxEncoder) {
        encoder.encodeStringArray(self.texts, forKey: "t")
        encoder.encodeInt32Array(self.dates, forKey: "d")
    }
    
    func appending(text: String, date: Int32) -> SGEditHistoryMessageAttribute {
        return SGEditHistoryMessageAttribute(
            texts: Array((self.texts + [text]).suffix(SGEditHistoryMessageAttribute.maxEntries)),
            dates: Array((self.dates + [date]).suffix(SGEditHistoryMessageAttribute.maxEntries))
        )
    }
}

/// Both attributes exist only on this device, so they have to survive every update that comes from the server.
func sgMergeLocalMessageAttributes(previous: [MessageAttribute], updated: inout [MessageAttribute]) {
    for attribute in previous {
        if attribute is SGDeletedMessageAttribute {
            if !updated.contains(where: { $0 is SGDeletedMessageAttribute }) {
                updated.append(attribute)
            }
        } else if attribute is SGEditHistoryMessageAttribute {
            if !updated.contains(where: { $0 is SGEditHistoryMessageAttribute }) {
                updated.append(attribute)
            }
        }
    }
}

func sgIsSelfDestructingMessage(_ message: Message) -> Bool {
    return message.attributes.contains(where: { $0 is AutoremoveTimeoutMessageAttribute || $0 is AutoclearTimeoutMessageAttribute })
}

/// Returns the edit history to store together with the new version of a message, or nil when there is nothing to add.
func sgUpdatedEditHistory(previousMessage: Message, updatedText: String) -> SGEditHistoryMessageAttribute? {
    guard SGSimpleSettings.shared.saveEditHistory else {
        return nil
    }
    guard previousMessage.id.namespace == Namespaces.Message.Cloud, !previousMessage.text.isEmpty, previousMessage.text != updatedText else {
        return nil
    }
    if sgIsSelfDestructingMessage(previousMessage) {
        return nil
    }
    var date = previousMessage.timestamp
    var history = SGEditHistoryMessageAttribute(texts: [], dates: [])
    for attribute in previousMessage.attributes {
        if let attribute = attribute as? EditedMessageAttribute {
            date = attribute.date
        } else if let attribute = attribute as? SGEditHistoryMessageAttribute {
            history = attribute
        }
    }
    return history.appending(text: previousMessage.text, date: date)
}

/// Marks messages that the server reports as deleted and returns the ones that must stay on the device.
/// Self-destructing and service messages are never kept.
func sgRetainDeletedMessages(transaction: Transaction, ids: [MessageId], channelPts: Int32? = nil) -> Set<MessageId> {
    let isEnabled = SGSimpleSettings.shared.saveDeletedMessages
    var retainedIds = Set<MessageId>()
    
    for id in ids {
        guard id.namespace == Namespaces.Message.Cloud, let message = transaction.getMessage(id) else {
            continue
        }
        let isAlreadyRetained = message.attributes.contains(where: { $0 is SGDeletedMessageAttribute })
        if !isAlreadyRetained {
            if !isEnabled || sgIsSelfDestructingMessage(message) || message.media.contains(where: { $0 is TelegramMediaAction }) {
                continue
            }
        }
        retainedIds.insert(id)
        if isAlreadyRetained && channelPts == nil {
            continue
        }
        
        transaction.updateMessage(id, update: { currentMessage in
            var storeForwardInfo: StoreMessageForwardInfo?
            if let forwardInfo = currentMessage.forwardInfo {
                storeForwardInfo = StoreMessageForwardInfo(authorId: forwardInfo.author?.id, sourceId: forwardInfo.source?.id, sourceMessageId: forwardInfo.sourceMessageId, date: forwardInfo.date, authorSignature: forwardInfo.authorSignature, psaType: forwardInfo.psaType, flags: forwardInfo.flags)
            }
            var attributes = currentMessage.attributes
            if !isAlreadyRetained {
                attributes.append(SGDeletedMessageAttribute(date: Int32(Date().timeIntervalSince1970)))
            }
            if let channelPts = channelPts {
                attributes.removeAll(where: { $0 is ChannelMessageStateVersionAttribute })
                attributes.append(ChannelMessageStateVersionAttribute(pts: channelPts))
            }
            return .update(StoreMessage(id: currentMessage.id, customStableId: nil, globallyUniqueId: currentMessage.globallyUniqueId, groupingKey: currentMessage.groupingKey, threadId: currentMessage.threadId, timestamp: currentMessage.timestamp, flags: StoreMessageFlags(currentMessage.flags), tags: currentMessage.tags, globalTags: currentMessage.globalTags, localTags: currentMessage.localTags, forwardInfo: storeForwardInfo, authorId: currentMessage.author?.id, text: currentMessage.text, attributes: attributes, media: currentMessage.media))
        })
    }
    
    return retainedIds
}
