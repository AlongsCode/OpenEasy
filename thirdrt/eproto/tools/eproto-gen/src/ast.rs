//! `.proto`（proto2 / proto3）抽象语法树定义。

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct ProtoFile {
    pub syntax: String,
    pub package: String,
    pub imports: Vec<String>,
    pub messages: Vec<MessageDef>,
    pub enums: Vec<EnumDef>,
    pub services: Vec<ServiceDef>,
}

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub enum FieldLabel {
    None,
    Optional,
    Required,
    Repeated,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct FieldDef {
    pub label: FieldLabel,
    pub field_type: String,
    pub name: String,
    pub number: i32,
    pub oneof_group: Option<String>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct MapFieldDef {
    pub key_type: String,
    pub value_type: String,
    pub name: String,
    pub number: i32,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct MessageDef {
    pub name: String,
    pub fields: Vec<FieldDef>,
    pub map_fields: Vec<MapFieldDef>,
    pub nested_messages: Vec<MessageDef>,
    pub nested_enums: Vec<EnumDef>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct EnumValueDef {
    pub name: String,
    pub number: i32,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct EnumDef {
    pub name: String,
    pub values: Vec<EnumValueDef>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RpcDef {
    pub name: String,
    pub req_stream: bool,
    pub req_type: String,
    pub resp_stream: bool,
    pub resp_type: String,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct ServiceDef {
    pub name: String,
    pub rpcs: Vec<RpcDef>,
}
