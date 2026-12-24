#pragma once

#include <exception>
#include <type_traits>
#include <utility>

#define DETAIL_CONCATENATE_IMPL(s1, s2) s1 ## s2
#define CONCATENATE(s1, s2) DETAIL_CONCATENATE_IMPL(s1, s2)

#ifdef __COUNTER__
#define ANONYMOUS_VARIABLE(str) CONCATENATE(str, __COUNTER__)
#else
#define ANONYMOUS_VARIABLE(str) CONCATENATE(str, __LINE__)
#endif

#define SCOPED_ACTION(...) \
	const __VA_ARGS__ ANONYMOUS_VARIABLE(scoped_object_)

namespace scope_exit_detail
{
	template<typename F>
	class ScopeExit
	{
	public:
		explicit ScopeExit(F&& Func) noexcept(std::is_nothrow_move_constructible_v<F>)
			: m_Func(std::move(Func))
		{}

		~ScopeExit() { m_Func(); }

		ScopeExit(const ScopeExit&) = delete;
		ScopeExit& operator=(const ScopeExit&) = delete;
		ScopeExit(ScopeExit&&) = delete;
		ScopeExit& operator=(ScopeExit&&) = delete;

	private:
		F m_Func;
	};

	template<typename F, bool OnException>
	class ScopeConditional
	{
	public:
		explicit ScopeConditional(F&& Func) noexcept(std::is_nothrow_move_constructible_v<F>)
			: m_Func(std::move(Func))
		{}

		~ScopeConditional() noexcept(OnException)
		{
			if ((std::uncaught_exceptions() > m_Uncaught) == OnException)
				m_Func();
		}

		ScopeConditional(const ScopeConditional&) = delete;
		ScopeConditional& operator=(const ScopeConditional&) = delete;
		ScopeConditional(ScopeConditional&&) = delete;
		ScopeConditional& operator=(ScopeConditional&&) = delete;

	private:
		F m_Func;
		int m_Uncaught = std::uncaught_exceptions();
	};

	enum class ScopeType { Exit, Fail, Success };

	template<ScopeType Type>
	struct ScopeHelper
	{
		template<typename F>
		auto operator+(F&& Func) const
		{
			if constexpr (Type == ScopeType::Exit)
				return ScopeExit<std::decay_t<F>>(std::forward<F>(Func));
			else
				return ScopeConditional<std::decay_t<F>, Type == ScopeType::Fail>(std::forward<F>(Func));
		}
	};
}

#define SCOPE_EXIT    SCOPED_ACTION(auto) = ::scope_exit_detail::ScopeHelper<::scope_exit_detail::ScopeType::Exit>{}    + [&]()
#define SCOPE_FAIL    SCOPED_ACTION(auto) = ::scope_exit_detail::ScopeHelper<::scope_exit_detail::ScopeType::Fail>{}    + [&]()
#define SCOPE_SUCCESS SCOPED_ACTION(auto) = ::scope_exit_detail::ScopeHelper<::scope_exit_detail::ScopeType::Success>{} + [&]()

