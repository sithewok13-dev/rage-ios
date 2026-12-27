// A list whose entries belong to everybody who has them: a copy of the list only copies pointers. The entries themselves
// never change. Reads like a std::vector<const T>.
#pragma once
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace rage {

template <class T>
class SharedEntries {
    using List = std::vector<std::shared_ptr<const T>>;

public:
    class const_iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer = const T*;
        using reference = const T&;
        const_iterator() = default;
        explicit const_iterator(typename List::const_iterator at) : at_(at) {}
        const T& operator*() const { return **at_; }
        const T* operator->() const { return at_->get(); }
        const_iterator& operator++() { return ++at_, *this; }
        const_iterator operator++(int) { return const_iterator(at_++); }
        bool operator==(const const_iterator& o) const { return at_ == o.at_; }
        bool operator!=(const const_iterator& o) const { return at_ != o.at_; }
        const std::shared_ptr<const T>& shared() const { return *at_; }

    private:
        typename List::const_iterator at_;
    };

    SharedEntries() = default;
    SharedEntries(std::initializer_list<T> all) {
        for (const T& t : all) push_back(t);
    }
    void push_back(T t) { list_.push_back(std::make_shared<const T>(std::move(t))); }
    void push_back(std::shared_ptr<const T> t) { list_.push_back(std::move(t)); }  // never null
    const_iterator begin() const { return const_iterator(list_.begin()); }
    const_iterator end() const { return const_iterator(list_.end()); }
    size_t size() const { return list_.size(); }
    bool empty() const { return list_.empty(); }
    const T& operator[](size_t i) const { return *list_[i]; }
    const T& front() const { return *list_.front(); }
    const T& back() const { return *list_.back(); }
    void clear() { list_.clear(); }
    void shrink_to_fit() { list_.shrink_to_fit(); }

private:
    List list_;
};

}  // namespace rage
