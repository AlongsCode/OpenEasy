//! 声明式 ERPC 方法路由、中间件与 `RPC上下文` 调度器（承载于 ERPC 1.0/2.0 帧，兼容原版回调）。

mod context;
mod dispatch;
mod mdata;
mod registry;

pub use context::{
    borrow_rpc_ctx, copy_rpc_ctx, ctor_rpc_ctx, dtor_rpc_ctx, get_rpc_ctx, insert_rpc_ctx,
    remove_rpc_ctx, RpcCtxInner,
};
pub use dispatch::{
    dispatch_rpc_events, finish_pending_rpc_fast, try_dispatch_rpc_fast, try_dispatch_rpc_method,
    FastRpcDispatch,
};
pub use mdata::mdata_to_json_value;
#[cfg(test)]
pub use registry::clear_declarative_registries;
pub use registry::{
    has_any_declarative_methods, lookup_rpc_method, matching_events, matching_middlewares,
    register_rpc_event, register_rpc_method, register_rpc_middleware, rpc_middleware_matches,
    AutoRpcEventEntry, AutoRpcMethodEntry, AutoRpcMiddlewareEntry, PfnAutoRpcThunk,
};
