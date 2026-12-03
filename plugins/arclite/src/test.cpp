#include "headers.hpp"

#include "msg.hpp"
#include "utils.hpp"
#include "sysutils.hpp"
#include "farutils.hpp"
#include "common.hpp"
#include "ui.hpp"
#include "archive.hpp"

static Error make_test_error(Int32 resultEOperationResult, bool encrypted,
		const std::wstring &arc_path, const std::wstring *item_path = nullptr)
{
	Error error;
	error.code = E_MESSAGE;
	switch (resultEOperationResult) {
		case NArchive::NExtract::NOperationResult::kUnsupportedMethod:
			error.messages.emplace_back(Far::get_msg(MSG_ERROR_EXTRACT_UNSUPPORTED_METHOD));
			break;
		case NArchive::NExtract::NOperationResult::kDataError:
			error.messages.emplace_back(Far::get_msg(
					encrypted ? MSG_ERROR_EXTRACT_DATA_ERROR_ENCRYPTED : MSG_ERROR_EXTRACT_DATA_ERROR));
			break;
		case NArchive::NExtract::NOperationResult::kCRCError:
			error.messages.emplace_back(Far::get_msg(
					encrypted ? MSG_ERROR_EXTRACT_CRC_ERROR_ENCRYPTED : MSG_ERROR_EXTRACT_CRC_ERROR));
			break;
		case NArchive::NExtract::NOperationResult::kUnavailable:
			error.messages.emplace_back(Far::get_msg(MSG_ERROR_EXTRACT_UNAVAILABLE_DATA));
			break;
		case NArchive::NExtract::NOperationResult::kUnexpectedEnd:
			error.messages.emplace_back(Far::get_msg(MSG_ERROR_EXTRACT_UNEXPECTED_END_DATA));
			break;
		case NArchive::NExtract::NOperationResult::kIsNotArc:
			error.messages.emplace_back(Far::get_msg(MSG_ERROR_EXTRACT_IS_NOT_ARCHIVE));
			break;
		case NArchive::NExtract::NOperationResult::kHeadersError:
			error.messages.emplace_back(Far::get_msg(MSG_ERROR_EXTRACT_HEADERS_ERROR));
			break;
		case NArchive::NExtract::NOperationResult::kWrongPassword:
			error.messages.emplace_back(Far::get_msg(MSG_ERROR_EXTRACT_WRONG_PASSWORD));
			break;
		default:
			error.messages.emplace_back(Far::get_msg(MSG_ERROR_EXTRACT_UNKNOWN));
			break;
	}
	if (item_path)
		error.messages.emplace_back(*item_path);
	error.messages.emplace_back(arc_path);
	return error;
}

template<bool UseVirtualDestructor>
class ArchiveTester
	: public IArchiveExtractCallback<UseVirtualDestructor>,
	  public ICryptoGetTextPassword<UseVirtualDestructor>,
	  public ComBase<UseVirtualDestructor>,
	  public ProgressMonitor
{
private:
	UInt32 src_dir_index;
	std::shared_ptr<Archive<UseVirtualDestructor>> archive;
	std::shared_ptr<Error> op_error;
	std::shared_ptr<std::atomic<bool>> aborted;

	std::wstring file_path;
	UInt32 file_index = 0;
	UInt64 completed;
	UInt64 total;
	std::atomic<bool> parent_progress_active{false};

	void do_update_ui() override
	{
		const unsigned c_width = 60;

		percent_done = calc_percent(completed, total);

		UInt64 speed;
		if (time_elapsed() == 0)
			speed = 0;
		else
			speed = al_round(static_cast<double>(completed) / static_cast<double>(time_elapsed())
					* static_cast<double>(ticks_per_sec()));

		std::wostringstream st;
		st << fit_str(file_path, c_width) << L'\n';
		st << std::setw(7) << format_data_size(completed, get_size_suffixes()) << L" / "
		   << format_data_size(total, get_size_suffixes()) << L" @ " << std::setw(9)
		   << format_data_size(speed, get_speed_suffixes()) << L'\n';
		st << Far::get_progress_bar_str(c_width, percent_done, 100) << L'\n';
		progress_text = st.str();
	}

	void update_progress()
	{
		if (aborted->load(std::memory_order_acquire))
			FAIL(E_ABORT);
		try {
			update_ui();
		} catch (const Error &e) {
			if (e.code == E_ABORT)
				aborted->store(true, std::memory_order_release);
			throw;
		}
	}

public:
	ArchiveTester(UInt32 src_dir_index, std::shared_ptr<Archive<UseVirtualDestructor>> archive,
			std::shared_ptr<Error> error_ptr, std::shared_ptr<std::atomic<bool>> abort_flag)
		: ProgressMonitor(Far::get_msg(MSG_PROGRESS_TEST)),
		  src_dir_index(src_dir_index),
		  archive(archive),
		  op_error(std::move(error_ptr)),
		  aborted(std::move(abort_flag)),
		  completed(0),
		  total(0)
	{}

	void enable_parent_progress(const std::wstring &name, UInt64 parent_total)
	{
		CriticalSectionLock lock(GetSync());
		file_path = name;
		total = parent_total;
		completed = 0;
		parent_progress_active.store(true, std::memory_order_release);
	}

	void update_parent_progress(UInt64 parent_total, UInt64 parent_completed)
	{
		if (!parent_progress_active.load(std::memory_order_acquire))
			return;
		CriticalSectionLock lock(GetSync());
		if (!parent_progress_active.load(std::memory_order_acquire))
			return;
		if (parent_total)
			total = parent_total;
		completed = parent_completed;
		update_progress();
	}

	UNKNOWN_IMPL_BEGIN
	UNKNOWN_IMPL_ITF(IProgress)
	UNKNOWN_IMPL_ITF(IArchiveExtractCallback)
	UNKNOWN_IMPL_ITF(ICryptoGetTextPassword)
	UNKNOWN_IMPL_END

	STDMETHODIMP SetTotal(UInt64 total_value) noexcept override
	{
		CriticalSectionLock lock(GetSync());
		COM_ERROR_HANDLER_BEGIN
		total = total_value;
		update_progress();
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP SetCompleted(const UInt64 *completeValue) noexcept override
	{
		CriticalSectionLock lock(GetSync());
		COM_ERROR_HANDLER_BEGIN
		if (completeValue) {
			completed = *completeValue;
			update_progress();
		}
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP
	GetStream(UInt32 index, ISequentialOutStream<UseVirtualDestructor> **outStream, Int32 askExtractMode) noexcept override
	{
		CriticalSectionLock lock(GetSync());
		COM_ERROR_HANDLER_BEGIN
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		file_index = index;
		const ArcFileInfo &file_info = archive->file_list[index];
		file_path = file_info.name;
		UInt32 parent_index = file_info.parent;
		while (parent_index != src_dir_index) {
			const ArcFileInfo &parent_file_info = archive->file_list[parent_index];
			file_path.insert(0, 1, L'/').insert(0, parent_file_info.name);
			parent_index = parent_file_info.parent;
		}
		update_progress();
		*outStream = nullptr;
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP PrepareOperation(Int32 askExtractMode) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP SetOperationResult(Int32 resultEOperationResult) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		if (resultEOperationResult == NArchive::NExtract::NOperationResult::kOK
				|| resultEOperationResult == NArchive::NExtract::NOperationResult::kDataAfterEnd)
			return S_OK;
		bool encrypted = !archive->m_password.empty() || archive->get_encrypted(file_index);
		if (resultEOperationResult == NArchive::NExtract::NOperationResult::kDataError
				|| resultEOperationResult == NArchive::NExtract::NOperationResult::kCRCError
				|| resultEOperationResult == NArchive::NExtract::NOperationResult::kWrongPassword) {
			archive->m_password.clear();
		}
		*op_error = make_test_error(resultEOperationResult, encrypted, archive->arc_path, &file_path);
		return E_ABORT;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP CryptoGetTextPassword(BSTR *password) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (archive->m_password.empty()) {
			ProgressSuspend ps(*this);
			if (!password_dialog(archive->m_password, archive->arc_path))
				FAIL(E_ABORT);
		}
		BStr(archive->m_password).detach(password);
		return S_OK;
		COM_ERROR_HANDLER_END
	}
};

template<bool UseVirtualDestructor>
class ParentArchiveTester
	: public IArchiveExtractCallback<UseVirtualDestructor>,
	  public ICryptoGetTextPassword<UseVirtualDestructor>,
	  public ComBase<UseVirtualDestructor>
{
private:
	std::shared_ptr<Archive<UseVirtualDestructor>> archive;
	UInt32 target_index;
	ComObject<ISequentialOutStream<UseVirtualDestructor>> out_stream;
	ArchiveTester<UseVirtualDestructor> *progress_tester;
	std::shared_ptr<Error> op_error;
	std::shared_ptr<std::atomic<bool>> aborted;
	std::atomic<UInt64> total_bytes{0};

public:
	ParentArchiveTester(std::shared_ptr<Archive<UseVirtualDestructor>> archive, UInt32 target_index,
			ISequentialOutStream<UseVirtualDestructor> *stream,
			ArchiveTester<UseVirtualDestructor> *progress_tester,
			std::shared_ptr<Error> error_ptr, std::shared_ptr<std::atomic<bool>> abort_flag)
		: archive(std::move(archive)),
		  target_index(target_index),
		  out_stream(stream),
		  progress_tester(progress_tester),
		  op_error(std::move(error_ptr)),
		  aborted(std::move(abort_flag))
	{}

	UInt64 get_total() const { return total_bytes.load(std::memory_order_acquire); }

	UNKNOWN_IMPL_BEGIN
	UNKNOWN_IMPL_ITF(IProgress)
	UNKNOWN_IMPL_ITF(IArchiveExtractCallback)
	UNKNOWN_IMPL_ITF(ICryptoGetTextPassword)
	UNKNOWN_IMPL_END

	STDMETHODIMP SetTotal(UInt64 total_value) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		total_bytes.store(total_value, std::memory_order_release);
		if (progress_tester)
			progress_tester->update_parent_progress(total_value, 0);
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP SetCompleted(const UInt64 *completeValue) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		if (completeValue && progress_tester)
			progress_tester->update_parent_progress(total_bytes.load(std::memory_order_acquire), *completeValue);
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP GetStream(UInt32 index, ISequentialOutStream<UseVirtualDestructor> **outStream,
			Int32 askExtractMode) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		*outStream = nullptr;
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		if (out_stream && index == target_index) {
			ComObject<ISequentialOutStream<UseVirtualDestructor>> stream_ref(out_stream);
			stream_ref.detach(outStream);
		}
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP PrepareOperation(Int32 askExtractMode) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		return S_OK;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP SetOperationResult(Int32 resultEOperationResult) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (aborted->load(std::memory_order_acquire))
			return E_ABORT;
		if (resultEOperationResult == NArchive::NExtract::NOperationResult::kOK
				|| resultEOperationResult == NArchive::NExtract::NOperationResult::kDataAfterEnd)
			return S_OK;
		bool encrypted = !archive->m_password.empty();
		if (resultEOperationResult == NArchive::NExtract::NOperationResult::kDataError
				|| resultEOperationResult == NArchive::NExtract::NOperationResult::kCRCError
				|| resultEOperationResult == NArchive::NExtract::NOperationResult::kWrongPassword) {
			archive->m_password.clear();
		}
		*op_error = make_test_error(resultEOperationResult, encrypted, archive->arc_path);
		return E_ABORT;
		COM_ERROR_HANDLER_END
	}

	STDMETHODIMP CryptoGetTextPassword(BSTR *password) noexcept override
	{
		COM_ERROR_HANDLER_BEGIN
		if (archive->m_password.empty()) {
			if (progress_tester) {
				ProgressSuspend ps(*progress_tester);
				if (!password_dialog(archive->m_password, archive->arc_path))
					FAIL(E_ABORT);
			} else if (!password_dialog(archive->m_password, archive->arc_path)) {
				FAIL(E_ABORT);
			}
		}
		BStr(archive->m_password).detach(password);
		return S_OK;
		COM_ERROR_HANDLER_END
	}
};

template<bool UseVirtualDestructor>
void Archive<UseVirtualDestructor>::prepare_test(UInt32 file_index, std::list<UInt32> &indices)
{
	const ArcFileInfo &file_info = file_list[file_index];
	if (file_info.is_dir) {
		FileIndexRange dir_list = get_dir_list(file_index);
		std::for_each(dir_list.first, dir_list.second, [&](UInt32 item) {
			prepare_test(item, indices);
		});
	} else {
		indices.push_back(file_index);
	}
}

template<bool UseVirtualDestructor>
void Archive<UseVirtualDestructor>::test(UInt32 src_dir_index, const std::vector<UInt32> &src_indices)
{
	DisableSleepMode dsm;

	std::list<UInt32> file_indices;
	for (unsigned i = 0; i < src_indices.size(); i++) {
		prepare_test(src_indices[i], file_indices);
	}

	std::vector<UInt32> indices;
	indices.reserve(file_indices.size());
	std::copy(file_indices.begin(), file_indices.end(),
			std::back_insert_iterator<std::vector<UInt32>>(indices));
	std::sort(indices.begin(), indices.end());

	auto op_error = std::make_shared<Error>();
	auto aborted = std::make_shared<std::atomic<bool>>(false);
	auto *tester_impl = new ArchiveTester<UseVirtualDestructor>(src_dir_index, this->shared_from_this(), op_error, aborted);
	ComObject<IArchiveExtractCallback<UseVirtualDestructor>> tester(tester_impl);

	UInt64 bFullSizeStream = 0;
	if (ex_stream) {
		ex_stream->Seek(0, STREAM_CTL_GETFULLSIZE, &bFullSizeStream);
	}

	if (ex_stream && parent && !bFullSizeStream) {
		ex_stream->Seek(0, STREAM_CTL_RESET, nullptr);
		UInt32 parent_index = (parent->m_chain_file_index != 0xFFFFFFFF) ? parent->m_chain_file_index : 0;
		UInt32 parent_indices[2] = { parent_index, 0 };

		auto parent_error = std::make_shared<Error>();
		auto *parent_tester_impl = new ParentArchiveTester<UseVirtualDestructor>(
				parent, parent_index, ex_out_stream, tester_impl, parent_error, aborted);
		ComObject<IArchiveExtractCallback<UseVirtualDestructor>> parent_tester(parent_tester_impl);

		std::promise<int> promise1;
		std::future<int> future1 = promise1.get_future();
		std::promise<int> promise2;
		std::future<int> future2 = promise2.get_future();

		std::thread ex_thread1([&]() {
			int errc = parent->in_arc->Extract(parent_indices, 1, 0, parent_tester);
			ex_stream->Seek(0, STREAM_CTL_FINISH, nullptr);
			promise1.set_value(errc);
		});

		std::thread ex_thread2([&]() {
			int errc = in_arc->Extract(indices.data(), static_cast<UInt32>(indices.size()), 1, tester);
			if (errc == S_OK && !aborted->load(std::memory_order_acquire) && !*op_error) {
				tester_impl->enable_parent_progress(arc_name(), parent_tester_impl->get_total());
				char drain_buf[64 * 1024];
				UInt32 nr = 0;
				while (!aborted->load(std::memory_order_acquire)
						&& ex_stream->Read(drain_buf, sizeof(drain_buf), &nr) == S_OK && nr > 0) {
				}
			}
			ex_stream->Seek(0, STREAM_CTL_FINISH, nullptr);
			promise2.set_value(errc);
		});

		bool thread1_done = false;
		bool thread2_done = false;
		while (!thread1_done || !thread2_done) {
			Far::g_fsf.DispatchInterThreadCalls();

			if (!thread1_done && future1.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
				thread1_done = true;

			if (!thread2_done && future2.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
				thread2_done = true;

			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}

		ex_thread1.join();
		ex_thread2.join();
		int errc1 = future1.get();
		int errc2 = future2.get();

		if (aborted->load(std::memory_order_acquire))
			FAIL(E_ABORT);
		if (*parent_error)
			throw *parent_error;
		if (*op_error)
			throw *op_error;
		COM_ERROR_CHECK(errc2);
		COM_ERROR_CHECK(errc1);
	} else {
		auto parent_error = std::make_shared<Error>();
		std::promise<int> promise;
		std::future<int> future = promise.get_future();
		std::thread test_thread([this, &indices, &tester, tester_impl, &parent_error, &aborted, &op_error, &promise]() {
			int errc = in_arc->Extract(indices.data(), static_cast<UInt32>(indices.size()), 1, tester);
			if (errc == S_OK && ex_stream && parent && !aborted->load(std::memory_order_acquire) && !*op_error) {
				UInt32 parent_index = (parent->m_chain_file_index != 0xFFFFFFFF) ? parent->m_chain_file_index : 0;
				UInt32 parent_indices[2] = { parent_index, 0 };
				ComObject<IArchiveExtractCallback<UseVirtualDestructor>> parent_tester(
						new ParentArchiveTester<UseVirtualDestructor>(
								parent, parent_index, nullptr, tester_impl, parent_error, aborted));
				tester_impl->enable_parent_progress(arc_name(), 0);
				errc = parent->in_arc->Extract(parent_indices, 1, 1, parent_tester);
			}
			promise.set_value(errc);
		});

		bool test_thread_done = false;
		while (!test_thread_done) {
			Far::g_fsf.DispatchInterThreadCalls();

			if (!test_thread_done && future.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
				test_thread_done = true;

			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}

		test_thread.join();
		int errc = future.get();
		if (aborted->load(std::memory_order_acquire))
			FAIL(E_ABORT);
		if (*parent_error)
			throw *parent_error;
		if (*op_error)
			throw *op_error;
		COM_ERROR_CHECK(errc);
	}
//	COM_ERROR_CHECK(in_arc->Extract(indices.data(), static_cast<UInt32>(indices.size()), 1, tester));
}

template class Archive<true>;
template class Archive<false>;
