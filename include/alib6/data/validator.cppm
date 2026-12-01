/**
 * @file validator.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Schema structure validator for AData trees / AData 动态数据结构 Schema 校验器 (alib6.data:validator)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.data:validator;
import std;
import alib6.core;
import :concepts;
import :kernel;

namespace pmr = std::pmr;

export namespace alib6::data {

    /// @brief Magic key for attaching object-level constraint strings in Schema Objects / Schema 对象自身约束的 Magic Key
    inline constexpr std::string_view magic_key_for_schema_restr = "[ALIB6_OBJ]";
    /// @brief Legacy magic key compatibility alias from alib5 / alib5 历史遗留 Magic Key 兼容别名
    inline constexpr std::string_view magic_key_for_schema_restr_legacy = "[ALIB5_OBJ]";

    /**
     * @brief AData dynamic data-tree Schema validator / AData 动态数据结构校验器
     *
     * Parses a declarative Schema encoded as an `AData` tree (`from_adata`) and validates
     * target `AData` documents (`validate`), supporting type checks, numeric/size bounds,
     * string enumerations, custom validation callbacks, tuple/homogeneous list schemas,
     * and in-place default value injection.
     *
     * @par Validator DSL EBNF Grammar
     * Restriction strings are tokenized by `alib6::Parser` (whitespace-delimited tokens,
     * `"..."` quoted strings with backslash escapes, and standalone metacharacters `(` `)`).
     * All directive keywords and type names are matched **case-insensitively**.
     * @code{.bnf}
     * (* Schema AData tree accepted by Validator::from_adata *)
     * schema_node      ::= null_node
     *                    | restriction_str
     *                    | list_schema
     *                    | tuple_schema
     *                    | object_schema ;
     *
     * list_schema      ::= "[" restriction_str "]"
     *                    | "[" [ "LIST" "," ] restriction_str [ "," ( default_value | elem_schema ) ] "]" ;
     *                      (* Note: "LIST" keyword is case-insensitive and may be omitted;
     *                         if TYPE is ARRAY, the 3rd element is parsed as elem_schema,
     *                         otherwise validated as default_value. *)
     *
     * tuple_schema     ::= "[" "TUPLE" "," schema_node { "," schema_node } "]" ;
     *                      (* Sets TYPE ARRAY, is_tuple = true, and MIN = MAX = element count. *)
     *
     * object_schema    ::= "{" [ magic_key ":" restriction_str "," ] { field_key ":" schema_node } "}" ;
     * magic_key        ::= "[ALIB6_OBJ]" | "[ALIB5_OBJ]" ;
     *
     * (* Restriction DSL string accepted by parse_restriction *)
     * restriction_str  ::= { directive } ;
     *
     * directive        ::= "OPTIONAL"
     *                    | "REQUIRED"
     *                    | "OVERRIDE_CONFLICT"
     *                    | "TYPE" type_name
     *                    | "VALIDATE" method_token [ "(" { arg_token } ")" ]
     *                    | "ENUM" "(" { item_token } ")"
     *                    | "MIN" number_token
     *                    | "MAX" number_token ;
     *
     * type_name        ::= "NONE" | "NULL" | "INT" | "DOUBLE"
     *                    | "STRING" | "VALUE" | "OBJECT" | "ARRAY" | "BOOL" ;
     *
     * method_token     ::= token ;        (* Custom validator name, interned in activated_validates_str_pool *)
     * arg_token        ::= token ;        (* Any Parser token other than ")" *)
     * item_token       ::= token ;        (* Allowed string literal; ENUM requires TYPE NONE/VALUE/STRING *)
     * number_token     ::= token ;        (* Parseable as double; MIN <= MAX enforced when both set *)
     * @endcode
     *
     * @note **PMR Allocator & Lifetime / PMR 分配器与生命周期说明**:
     * All internal nodes, error vectors, and interned method names allocate from `allocator`.
     * `Node::Validate::method` views point into `activated_validates_str_pool` and are
     * automatically rebound by `rebind_pool_strings()` on copy/move construction and assignment.
     */
    struct Validator {

        /**
         * @brief Compiled schema constraint node / 编译后的校验规则节点
         */
        struct Node {
            /// @brief Value/container type restriction / 节点类型约束枚举
            enum TypeRestrict : u8 {
                RNone,
                RNull,
                RValue,
                RString,
                RInt,
                RDouble,
                RBool,
                RArray,
                RObject
            };

            bool required{true};                     ///< Whether key presence is mandatory / 是否必填
            TypeRestrict type_restrict{RNone};       ///< Expected AData/Value type / 期望类型约束

            Value min_length;                        ///< Minimum size (string/array/object) or minimum numeric value / 最小长度或数值下限
            Value max_length;                        ///< Maximum size (string/array/object) or maximum numeric value / 最大长度或数值上限

            /**
             * @brief Custom validation callback invocation descriptor / 自定义校验方法调用描述
             */
            struct Validate {
                std::string_view method;             ///< Interned method name (points into Validator::activated_validates_str_pool) / 池化方法名视图
                pmr::vector<pmr::string> args;       ///< Optional argument list from DSL `(...)` / 可选参数列表

                explicit Validate(memory_resource* mem = get_default_resource())
                    : args(mem) {}

                Validate(const Validate& other, memory_resource* mem)
                    : method(other.method), args(other.args, mem) {}

                Validate(Validate&& other, memory_resource* mem)
                    : method(other.method), args(std::move(other.args), mem) {}

                Validate(const Validate&) = default;
                Validate(Validate&&) noexcept = default;
                Validate& operator=(const Validate&) = default;
                Validate& operator=(Validate&&) noexcept = default;
            };

            pmr::vector<Validate> validates;         ///< Registered custom validators on this node / 自定义校验器列表
            std::optional<AData> default_value{std::nullopt}; ///< Default value injected when null or missing / 缺省或为 null 时注入的默认值

            pmr::unordered_set<
                pmr::string,
                alib6::TransparentStringHash,
                alib6::TransparentStringEqual
            > enums;                                 ///< Allowed enum string values / 允许的枚举值集合

            pmr::unordered_map<pmr::string, Node> children; ///< Child constraints for Object nodes / 对象子键约束映射
            pmr::vector<Node> array_subs;            ///< Element (size 1) or tuple element schemas / 数组元素或元组按位规则

            bool is_tuple{false};                    ///< True if parsed from TUPLE schema / 是否为定长异构元组模式
            bool override_if_conflict{false};        ///< Override mismatched value with default_value if set / 类型冲突时是否用默认值覆盖

            explicit Node(memory_resource* mem = get_default_resource())
                : min_length(mem)
                , max_length(mem)
                , validates(mem)
                , enums(mem)
                , children(mem)
                , array_subs(mem) {
                reset();
            }

            Node(const Node& other, memory_resource* mem)
                : required(other.required)
                , type_restrict(other.type_restrict)
                , min_length(other.min_length, mem)
                , max_length(other.max_length, mem)
                , validates(mem)
                , default_value(std::nullopt)
                , enums(other.enums, mem)
                , children(other.children, mem)
                , array_subs(other.array_subs, mem)
                , is_tuple(other.is_tuple)
                , override_if_conflict(other.override_if_conflict) {
                validates.reserve(other.validates.size());
                for (const auto& v : other.validates) {
                    validates.emplace_back(v, mem);
                }
                if (other.default_value) {
                    default_value.emplace(*other.default_value, mem);
                }
            }

            Node(const Node& other)
                : Node(other, other.validates.get_allocator().resource()) {}

            Node(Node&& other) noexcept = default;

            Node(Node&& other, memory_resource* mem)
                : required(other.required)
                , type_restrict(other.type_restrict)
                , min_length(std::move(other.min_length))
                , max_length(std::move(other.max_length))
                , validates(std::move(other.validates), mem)
                , default_value(std::move(other.default_value))
                , enums(std::move(other.enums), mem)
                , children(std::move(other.children), mem)
                , array_subs(std::move(other.array_subs), mem)
                , is_tuple(other.is_tuple)
                , override_if_conflict(other.override_if_conflict) {}

            Node& operator=(Node&&) noexcept = default;

            Node& operator=(const Node& other) {
                if (this == &other) return *this;
                required = other.required;
                type_restrict = other.type_restrict;
                min_length = other.min_length;
                max_length = other.max_length;
                validates = other.validates;
                if (other.default_value) {
                    default_value.emplace(*other.default_value, validates.get_allocator().resource());
                } else {
                    default_value.reset();
                }
                enums = other.enums;
                children = other.children;
                array_subs = other.array_subs;
                is_tuple = other.is_tuple;
                override_if_conflict = other.override_if_conflict;
                return *this;
            }

            /// @brief Reset all node constraints to defaults / 将当前规则节点重置为初始默认状态
            void reset() {
                required = true;
                type_restrict = RNone;
                min_length.set("");
                max_length.set("");
                validates.clear();
                default_value = std::nullopt;
                enums.clear();
                children.clear();
                array_subs.clear();
                is_tuple = false;
                override_if_conflict = false;
            }
        };

        /**
         * @brief Validation diagnostics result container (PMR) / 校验结果反馈载体
         */
        struct Result {
            bool enable_string_errors{true};
            bool enable_missing{true};
            bool success{true};
            pmr::vector<pmr::string> recorded_errors;

            pmr::unordered_set<
                pmr::string,
                alib6::TransparentStringHash,
                alib6::TransparentStringEqual
            > missings;

            explicit Result(memory_resource* mem = get_default_resource())
                : recorded_errors(mem), missings(mem) {}

            /// @brief Clear recorded errors and missing validators / 重置校验状态并清空错误与缺失方法记录
            void reset() {
                success = true;
                recorded_errors.clear();
                missings.clear();
            }

            /**
             * @brief Record a formatted validation error and mark result as failed / 记录格式化错误信息并置 success 为 false
             * @param fmt std::format format string / 格式化模板串
             * @param args Format arguments / 格式化参数
             */
            template<class... Args>
            void record_error(std::format_string<Args...> fmt, Args&&... args) {
                if (enable_string_errors) {
                    auto& str = recorded_errors.emplace_back();
                    std::format_to(std::back_inserter(str), fmt, std::forward<Args>(args)...);
                }
                success = false;
            }

            /// @brief Record a missing custom validator name when enable_missing is true / 记录未注册的自定义校验方法名
            void missing_validate(std::string_view m) {
                if (enable_missing) missings.emplace(m);
            }

            /**
             * @brief Format validation diagnostics into an appendable target (log stream / pmr::string) / 把校验诊断写入任意可追加的目标
             * @note Containers are formatted directly via std::format range formatting without intermediate allocations / 直接走 range 格式化写入目标缓冲，无中间分配
             */
            template<class Target>
            void write_to_log(Target& target) const {
                std::format_to(
                    std::back_inserter(target),
                    "Validator::Result(success={}, errors={}, missing={})",
                    success, recorded_errors, missings
                );
            }
        };

        /// @brief Custom validation callback signature / 自定义校验回调函数签名
        using ValidateMethod = std::function<bool(AData& node, pmr::vector<pmr::string>& args)>;

        Node root;                                                           ///< Root schema node / 根约束规则节点
        alib6::str::StringPool<pmr::string> activated_validates_str_pool;    ///< Pool owning interned VALIDATE method names / 校验方法名字符串常量池
        pmr::unordered_map<std::string_view, ValidateMethod> validates;      ///< Registered custom validators / 已注册自定义校验器映射
        memory_resource* allocator;                                          ///< Bound PMR memory resource / 绑定的 PMR 内存资源

        explicit Validator(memory_resource* mem = get_default_resource())
            : root(mem), activated_validates_str_pool(mem), validates(mem), allocator(mem) {}

        Validator(const AData& d, memory_resource* mem = get_default_resource())
            : root(mem), activated_validates_str_pool(mem), validates(mem), allocator(mem) {
            from_adata(d);
        }

        /// @brief Rebind all Node::Validate::method views to this validator's string pool / 将所有节点的方法名视图重绑定至当前字符串池
        void rebind_pool_strings(Node& n) {
            for (auto& v : n.validates) {
                v.method = activated_validates_str_pool.get(v.method);
            }
            for (auto& [k, ch] : n.children) {
                rebind_pool_strings(ch);
            }
            for (auto& sub : n.array_subs) {
                rebind_pool_strings(sub);
            }
        }

        Validator(const Validator& other, memory_resource* mem = get_default_resource())
            : root(other.root, mem)
            , activated_validates_str_pool(mem)
            , validates(mem)
            , allocator(mem) {
            rebind_pool_strings(root);
            for (const auto& [k, fn] : other.validates) {
                validates.emplace(activated_validates_str_pool.get(k), fn);
            }
        }

        Validator(Validator&& other) noexcept
            : root(std::move(other.root))
            , activated_validates_str_pool(std::move(other.activated_validates_str_pool))
            , validates(other.allocator)
            , allocator(other.allocator) {
            rebind_pool_strings(root);
            for (auto& [k, fn] : other.validates) {
                validates.emplace(activated_validates_str_pool.get(k), std::move(fn));
            }
            other.validates.clear();
        }

        Validator& operator=(const Validator& other) {
            if (this == &other) return *this;
            root = other.root;
            rebind_pool_strings(root);
            validates.clear();
            for (const auto& [k, fn] : other.validates) {
                validates.emplace(activated_validates_str_pool.get(k), fn);
            }
            return *this;
        }

        Validator& operator=(Validator&& other) noexcept {
            if (this == &other) return *this;
            root = std::move(other.root);
            activated_validates_str_pool = std::move(other.activated_validates_str_pool);
            rebind_pool_strings(root);
            validates.clear();
            for (auto& [k, fn] : other.validates) {
                validates.emplace(activated_validates_str_pool.get(k), std::move(fn));
            }
            other.validates.clear();
            return *this;
        }

        /**
         * @brief Register a named custom validation callback / 注册自定义校验回调方法
         * @param name Method name referenced by `VALIDATE <name>` / 对应 `VALIDATE <name>` 的方法名
         * @param method Callable returning true if valid / 校验回调函数
         * @return Reference to stored ValidateMethod / 已存储的回调引用
         */
        ValidateMethod& emplace_validate_method(std::string_view name, ValidateMethod method) {
            return validates.emplace(activated_validates_str_pool.get(name), std::move(method)).first->second;
        }

        /**
         * @brief Compile Schema constraints from an AData tree / 从 AData 树解析 Schema 约束规则
         * @param doc Input Schema AData document / Schema 描述文档
         * @return pmr::string Parse error diagnostics (empty on success) / 解析中的错误信息（长度为 0 表示无错误成功）
         */
        pmr::string from_adata(const AData& doc);

        /**
         * @brief Validate target AData document and inject defaults in-place / 校验目标 AData 数据树并就地补全默认值
         * @param doc Target AData tree (may be mutated by default injection or OVERRIDE_CONFLICT) / 待校验数据树
         * @param result Output diagnostic carrier / 校验结果输出载体
         * @param ignore_missing Skip missing-key checks and default synthesis when true / 是否忽略缺失键检查与默认值补全
         * @return true if validation succeeds, false otherwise / 校验通过返回 true，否则返回 false
         */
        bool validate(AData& doc, Result& result, bool ignore_missing = false);

        /**
         * @brief Validate target AData document and return a freshly allocated Result / 校验目标 AData 数据树并返回 Result
         * @param doc Target AData tree / 待校验数据树
         * @param ignore_missing Skip missing-key checks when true / 是否忽略缺失键
         * @return Result allocated using this Validator's PMR resource / 使用当前 Validator 内存资源构造的 Result
         */
        [[nodiscard]] Result validate(AData& doc, bool ignore_missing = false) {
            Result r(allocator);
            validate(doc, r, ignore_missing);
            return r;
        }
    };

    namespace debug {
        /**
         * @brief Pretty-print Validator rule tree to std::cout for debugging / 调试打印 Validator 规则树结构
         * @param node Root or subtree node to print / 待打印的规则节点
         * @param depth Current indentation depth / 当前缩进深度
         * @param label Display label for the node / 节点标签名
         */
        void print_validator(const Validator::Node& node, int depth = 0, const std::string& label = "");
    }

} // namespace alib6::data

export namespace std {
    /**
     * @brief Validator::Result 的 std::format 支持 (经 write_to_log 渲染诊断文本)
     */
    template<>
    struct formatter<alib6::data::Validator::Result> : formatter<string_view> {
        auto format(const alib6::data::Validator::Result& result, format_context& ctx) const {
            std::pmr::string rendered;
            result.write_to_log(rendered);
            return formatter<string_view>::format(rendered, ctx);
        }
    };
}
