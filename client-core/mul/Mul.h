#ifndef HYBRID_CLIENT_CORE_MUL_H_
#define HYBRID_CLIENT_CORE_MUL_H_

// 启动局域网 IPv4 组播的发送和接收。
class Mul {
public:
  static Mul& GetInstance();

  Mul(const Mul&) = delete;
  Mul& operator=(const Mul&) = delete;

  // 已经启动时直接返回。
  void start();

private:
  Mul() = default;
  ~Mul() = default;
};

#endif
