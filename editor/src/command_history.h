#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>
// All commands are already applied. Undo/redo moves the cursor only after a successful replay.
class CommandHistory {
  public:
    struct Command {
        std::string label;
        size_t bytes;
        std::function<bool(bool)> replay;
    };
    explicit CommandHistory(size_t limit = 256u * 1024 * 1024) : limit_(limit) {}
    void clear() {
        commands_.clear();
        cursor_ = bytes_ = 0;
    }
    void push(Command command) {
        while (commands_.size() > cursor_) {
            bytes_ -= commands_.back().bytes;
            commands_.pop_back();
        }
        if (command.bytes > limit_) {
            clear();
            return;
        }
        bytes_ += command.bytes;
        commands_.push_back(std::move(command));
        ++cursor_;
        while (bytes_ > limit_) {
            bytes_ -= commands_.front().bytes;
            commands_.erase(commands_.begin());
            --cursor_;
        }
    }
    bool undo() {
        if (!cursor_ || !commands_[cursor_ - 1].replay(false))
            return false;
        --cursor_;
        return true;
    }
    bool redo() {
        if (cursor_ == commands_.size() || !commands_[cursor_].replay(true))
            return false;
        ++cursor_;
        return true;
    }
    bool can_undo() const { return cursor_ != 0; }
    bool can_redo() const { return cursor_ < commands_.size(); }
    size_t bytes() const { return bytes_; }

  private:
    std::vector<Command> commands_;
    size_t cursor_ = 0, bytes_ = 0, limit_;
};
