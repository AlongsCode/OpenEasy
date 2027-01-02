// wv_com.inc - minimal COM RAII helper for no-CRT builds (v4.10)
template <typename T>
struct ComRef {
    T* p;
    ComRef() : p(nullptr) {}
    ~ComRef() { reset(); }
    void reset() { if (p) { p->Release(); p = nullptr; } }
    void attach(T* q) { reset(); p = q; }
    T* detach() { T* q = p; p = nullptr; return q; }
    T** addr() { reset(); return &p; }
    T* get() const { return p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
private:
    ComRef(const ComRef&);
    ComRef& operator=(const ComRef&);
};
